// Crate Digger for MPC / Force: the MPC Plugin SDK front end (framework/mpc_plugin.h) around the unchanged schwung-webstream core
// (src/dsp/yt_stream_plugin.c, built with -DYT_POSIX_SPAWN: no fork() inside the MPC).
//
// The core renders on a worker thread into a ring buffer and the audio callback only copies from it: the core takes locks, starts ffmpeg and
// reads pipes while rendering, none of which may happen on the MPC's audio thread. The filter steppers, SEARCH, the transport buttons, the
// popup keyboard, the status readouts and the eight result rows are host parameters in the frozen order of vst/params.json (103, the order of
// the 1.x wrapper build). Their text is the parameter's value text: the worker keeps the host in step with the plugin's own state
// (steppers, lit buttons, the playing row, every readout) and asks it to re-read the text when it changes.
//
// The engine bundle (yt-dlp, python, ffmpeg) is found at run time, in this order: an existing 1.x install (/sdcard/vst/cratedigger), the
// plugin folder's Content/engine, and, when that folder cannot run programs (exFAT drives), a copy of it made once on the internal drive.
// State: the framework saves every parameter by id; the typed search text goes in the extra state. A project saved by the 1.x wrapper build
// ("g=..;s=..;..." text) is still read: effSetChunk is wrapped in VSTPluginMain below.

#include "mpc_plugin.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <fstream>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <dlfcn.h>
#include <signal.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "plugin_api_v1.h"
#include "engine_modes.h"
#include "cratedig_tables.h"
#include "params_gen.h"
#include "varispeed.h"
#include "label_tints.h"
#include "sample/session.h"
#include "sample/pad_player.h"
#include "sample/pad_notes.h"
#include "sample/crate.h"
#include "sample/library.h"
#include "sample/factory_presets.h"
#include "sample/spawn_io.h"

extern "C" plugin_api_v2_t *move_plugin_init_v2(const host_api_v1_t *host);
extern "C" void yt_set_token_file(const char *path);
extern char **environ;

#ifndef CD_NAME
#define CD_NAME "Crate Digger"
#endif
#ifndef CD_UID
#define CD_UID 'C', 'r', 'D', 'g'
#endif
#define CD_FOURCC(...) MPC_FOURCC(__VA_ARGS__)   // expands CD_UID before MPC_FOURCC counts its arguments

/* ---- constants ------------------------------------------------------------ */
static const int BLOCK = 128;             /* core's native block (44.1 kHz, same as Move) */
static const int RING = 16384;            /* frames, power of two */
static const int TARGET_FILL = 2048;      /* ~46 ms kept ahead of MPC */
static const int SLOTS = 8;               /* result rows per page */
enum { DIM_GENRE, DIM_STYLE, DIM_DECADE, DIM_REGION, DIM_COUNTRY, NDIMS };
enum { SRC_DISCOGS, SRC_CHANNEL, SRC_YOUTUBE, SRC_CRATE, SRC_LIBRARY, NSOURCES };
enum { VIEW_SEARCH, VIEW_CRATE, VIEW_LIBRARY };   /* what the result rows show */
static const char *const SOURCE_NAMES[NSOURCES] = {"discogs", "channel", "youtube", "crate", "library"};   /* the daemon never sees the last two */
static const int MAX_PAGES = cd::Crate::MAX / SLOTS;
static const size_t QUERY_MAX = 48;       /* typed search text, characters */
static const size_t CHANNELS_MAX = 16;
/* YOUTUBE tab: the length window (minutes; 0 = any) and the music-only switch, for the channel and YouTube sources. */
static const int MIN_LENS[] = {0, 1, 2, 3, 5, 10};
static constexpr int MAX_LENS[] = {0, 5, 6, 10, 15, 20, 30, 60};
static const int MAX_LEN_15 = 4;
static_assert(MAX_LENS[MAX_LEN_15] == 15, "the default of MAX LENGTH");
static const int NMIN_LENS = (int)(sizeof MIN_LENS / sizeof *MIN_LENS), NMAX_LENS = (int)(sizeof MAX_LENS / sizeof *MAX_LENS);
static const long KEY_REPEAT_MS = 150;
static const long TAP_GAP_MS = 300;   /* same popup key twice inside this is one tap */
struct Channel { std::string link, name; };   /* one line of channels.txt */
static const int ART_SIDE = 16, ART_CELLS = ART_SIDE * ART_SIDE;   /* the cover on the deck skin's label */
/* a colour as one of the label cells' 512 swatches: 8 levels of red, green, blue (tools/skin_deck.py draws the same swatches) */
static inline unsigned short art_index(int r, int g, int b) {
    return (unsigned short)((((r * 7 + 127) / 255) << 6) | (((g * 7 + 127) / 255) << 3) | ((b * 7 + 127) / 255));
}
static inline void art_blank(unsigned short *cells) {   /* no cover: black cells, no dots on the dark display */
    for (int i = 0; i < ART_CELLS; ++i) cells[i] = 0;
}

/* Everything the old wrapper's Plugin struct held, minus the VST glue. Guarded by `lock`. */
struct Engine {
    plugin_api_v2_t *api = nullptr;
    void *core = nullptr;                 /* null until the worker has found the engine bundle and created the core */
    std::string engine_error;             /* set when no engine bundle could be found or prepared */
    std::mutex lock;                      /* serialises every core call and every field below */
    int16_t ring[RING * 2];
    std::atomic<uint32_t> wpos{0}, rpos{0};
    int dim[NDIMS] = {0, 0, 0, 0, 0};     /* filter selection */
    int page = 0;
    float gain = 1.0f;
    /* the deck: varispeed like a turntable (pitch and tempo together). pitch -1..1 is the fader, x2 doubles its range (8% -> 16%),
       speed45 plays a 33 at 45 (x1.35). The rate itself is computed by rate_of() and read by the audio callback. */
    float pitch = 0.0f;
    bool x2 = false, speed45 = false;
    int skin = 0;                         /* 0 = the sampler skin, 1 = the deck skin; global, see skin_path */
    float platter = 0.0f;                 /* the record's angle in degrees, turning while it plays (the deck skin's spinning record) */
    int arm = 0;                          /* the tonearm, 0..255: how far into the track the stylus is (dragging it seeks) */
    int tint = 0;                         /* the centre label's colour, 0..23 (from the cover art when there is one) */
    unsigned char wave[cd::ENV_COLS];     /* the SAMPLE tab's waveform: per column, zone * 16 + height (0..47) */
    unsigned short art[ART_CELLS];        /* the deck skin's label display: the cover, 16 x 16 dots, each 8-level RGB (art_index) */
    int source = SRC_DISCOGS;             /* SOURCES tab: where SEARCH digs */
    int min_len = 0, max_len = MAX_LEN_15;   /* SOURCES tab: indices into MIN_LENS / MAX_LENS; a new instance leaves mixes and whole sides out */
    bool music = false;                   /* YOUTUBE tab: YouTube Music songs only */
    int chan = 0;                         /* index into channels */
    std::vector<Channel> channels;        /* channels.txt, reloaded when its mtime changes */
    std::string channels_path;
    time_t channels_mtime = -1;
    std::string query;                    /* typed on the popup keyboard */
    bool kb = false;                      /* popup keyboard shown */
    int last_key = -1;                    /* the popup keyboard's last key and when, to drop a repeat of one tap */
    std::chrono::steady_clock::time_point last_key_at;
    std::chrono::steady_clock::time_point search_at;
    int searched_source = SRC_DISCOGS;    /* what the last SEARCH asked, for the status text */
    /* Transport Sync: a tapped result loads and buffers, then waits for MPC's Play. */
    bool sync = false;
    bool hold = false;                    /* a track is buffered and waiting */
    bool sync_started = false;            /* MPC Play released the current track */
    std::atomic<bool> transport_playing{false};
    std::atomic<int> transport_edge{0};   /* +1 = MPC started, -1 = MPC stopped; worker consumes */
    /* SAMPLE tab (src/sample): the pads of the dug record. The session and player belong to the plugin class; set once. */
    cd::SampleSession *session = nullptr;
    int pad_sel = 0;                      /* the pad the edit keys act on */
    bool auto_dig = true;                 /* dig every record as it starts playing */
    unsigned exp_mask = 0xff;             /* the pads EXPORT writes */
    bool bits24 = false, tempo_lock = false, choke = true;
    int quantize = 0;                     /* cd::Quantize */
    int pad_modes[8] = {};                /* cd::PadMode of each pad: the MODE knob edits the selected pad's */
    int pad_notes[8] = {36, 37, 38, 39, 40, 41, 42, 43};   /* each pad's MIDI note (pad_notes.h): base_note is the selected pad's */
    bool learning = false;                /* LEARN: the next note in is the selected pad's */
    std::string dug_url;                  /* the record the pads came from */
    cd::Recipe recall;                    /* a loaded project's pads, until the worker hands them to the session */
    std::string no_auto;                  /* the record on the deck when they came: AUTO CHOP must not replace them with its pads */
    cd::Record now;                       /* the record last put on the deck, from a search or from the crate */
    std::string next_url;                 /* the record being made ready while this one plays (prepareNext) */
    bool crate_play = false;              /* it came from the crate: its pads come back, AUTO CHOP or not */
    /* MY CRATE and the dig presets (sample/crate.h): copies of what the library thread last read, and what it is asked to write */
    std::vector<cd::Record> crate;
    std::vector<cd::Preset> presets = cd::factory_presets();   /* the user's own, then the factory's */
    size_t own_presets = 0;
    int view = VIEW_SEARCH;               /* the result rows: the last search, or `list` (the crate, the library) */
    std::string crate_query;
    std::vector<cd::Record> list;         /* the crate's records that match it, or what the library search found */
    /* LIBRARY: the user's own files (sample/library.h); searched and scanned on the library's threads */
    bool lib_ask = false;                 /* a search is wanted */
    bool lib_wait = false;                /* ... and not answered yet */
    cd::LibraryQuery lib_query;
    int lib_scan = -1;                    /* files looked at by the scan that runs, -1 for none */
    size_t lib_total = 0, lib_size = 0;   /* tracks that matched, tracks in the index */
    bool lib_on = false;                  /* LIBRARY has been picked: the drives are looked after from here on */
    std::vector<std::pair<cd::Record, bool>> star_req;   /* a record to put in (true) or take out */
    cd::Preset preset_req;                /* to save: named */
    std::string preset_del;               /* to delete */
    std::string preset_name;              /* the chosen preset, "" for none */
    long long del_at = 0;                 /* DELETE was tapped once: a second tap soon after does it */
    std::string notice;                   /* a line for the search status, until notice_at */
    long long notice_at = 0;
};
typedef Engine Plugin;   /* the helpers below keep their old signatures */

/* ---- small helpers -------------------------------------------------------- */
static FILE *g_log;
/* [sec.msec] prefix lines up against the engine's own /tmp/webstream-runtime.log (also wall-clock-stamped), so a bug report's two log files
 * can be read as one timeline. */
#define LOG(...) do { if (g_log) { \
        auto __now = std::chrono::system_clock::now().time_since_epoch(); \
        long long __ms = std::chrono::duration_cast<std::chrono::milliseconds>(__now).count(); \
        std::fprintf(g_log, "[%lld.%03lld] ", __ms / 1000, __ms % 1000); \
        std::fprintf(g_log, __VA_ARGS__); std::fflush(g_log); \
    } } while (0)

static std::string core_get(Plugin *p, const char *key) {
    if (!p->core) return std::string();
    char buf[4096];   /* a file's link can be long */
    int n = p->api->get_param(p->core, key, buf, sizeof buf);
    return n > 0 ? std::string(buf, (size_t)(n < (int)sizeof buf ? n : (int)sizeof buf - 1)) : std::string();
}
static void core_set(Plugin *p, const char *key, const char *val) {
    if (p->core) p->api->set_param(p->core, key, val);
}
static std::string core_get_idx(Plugin *p, const char *fmt, int i) {
    char key[64];
    std::snprintf(key, sizeof key, fmt, i);
    return core_get(p, key);
}
static std::string upper(std::string s) {
    for (auto &c : s) c = (char)std::toupper((unsigned char)c);
    return s;
}

/* ---- filter lists (cratedig_tables.h, shared with the Force host) --------- */
static int dim_count(Plugin *p, int d) {
    switch (d) {
    case DIM_GENRE: return N_CRATEDIG_GENRES;
    case DIM_STYLE: return styles_for_genre(CRATEDIG_GENRES[p->dim[DIM_GENRE]])->n;
    case DIM_DECADE: return N_CRATEDIG_DECADES;
    case DIM_REGION: return N_CRATEDIG_REGIONS;
    default: return N_COUNTRIES_BY_REGION[p->dim[DIM_REGION]];
    }
}
static const char *dim_value(Plugin *p, int d) {
    int i = p->dim[d];
    switch (d) {
    case DIM_GENRE: return CRATEDIG_GENRES[i];
    case DIM_STYLE: return styles_for_genre(CRATEDIG_GENRES[p->dim[DIM_GENRE]])->styles[i];
    case DIM_DECADE: return CRATEDIG_DECADES[i];
    case DIM_REGION: return CRATEDIG_REGIONS[i];
    default: return CRATEDIG_COUNTRIES_BY_REGION[p->dim[DIM_REGION]][i];
    }
}
static void set_dim(Plugin *p, int d, int i) {
    int n = dim_count(p, d);
    if (i < 0) i = 0;
    if (i > n - 1) i = n - 1;
    const bool changed = p->dim[d] != i;
    p->dim[d] = i;
    if (changed && d == DIM_GENRE) p->dim[DIM_STYLE] = 0;       /* style list depends on genre */
    if (changed && d == DIM_REGION) p->dim[DIM_COUNTRY] = 0;    /* country list depends on region */
}

static std::string json_escape(const char *s) {
    std::string o;
    for (; *s; s++) {
        if (*s == '"' || *s == '\\') o += '\\';
        o += *s;
    }
    return o;
}

/* ---- results -------------------------------------------------------------- */
static int result_count(Plugin *p) { return p->view != VIEW_SEARCH ? (int)p->list.size() : std::atoi(core_get(p, "search_count").c_str()); }
static int page_count(Plugin *p) { int n = result_count(p); return n > 0 ? (n + SLOTS - 1) / SLOTS : 1; }

static cd::Record result_at(Plugin *p, int idx) {
    if (p->view != VIEW_SEARCH) return idx >= 0 && idx < (int)p->list.size() ? p->list[(size_t)idx] : cd::Record();
    cd::Record e;
    e.r.url = core_get_idx(p, "search_result_url_%d", idx);
    e.r.title = core_get_idx(p, "search_result_title_%d", idx);
    e.channel = core_get_idx(p, "search_result_channel_%d", idx);
    e.year = core_get_idx(p, "search_result_year_%d", idx);
    e.duration = core_get_idx(p, "search_result_duration_%d", idx);
    e.provider = core_get_idx(p, "search_result_provider_%d", idx);
    e.art = core_get_idx(p, "search_result_art_%d", idx);
    return e;
}
static std::string full_title(const cd::Record &e) { return e.channel.empty() ? e.r.title : e.r.title + " - " + e.channel; }
static int crate_find(Plugin *p, const std::string &url) {
    if (!url.empty()) for (size_t i = 0; i < p->crate.size(); ++i) if (p->crate[i].r.url == url) return (int)i;
    return -1;
}
static void crate_list(Plugin *p) {   /* the rows, after the crate or the text changed */
    if (p->view != VIEW_CRATE) return;
    p->list = cd::Crate::matching(p->crate, p->crate_query);
    p->page = std::max(0, std::min(p->page, page_count(p) - 1));
}
static long long now_ms() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
static void library_ask(Plugin *p);
static void set_source(Plugin *p, int v) {   /* picking MY CRATE or LIBRARY shows it at once; picking another source brings the last search back */
    if (v < 0 || v >= NSOURCES || v == p->source) return;
    const bool lib = v == SRC_LIBRARY, own = lib || v == SRC_CRATE, was = p->source == SRC_CRATE || p->source == SRC_LIBRARY;
    p->source = v;
    if (own || was) { p->view = v == SRC_CRATE ? VIEW_CRATE : v == SRC_LIBRARY ? VIEW_LIBRARY : VIEW_SEARCH; p->crate_query.clear(); p->page = 0; if (lib) library_ask(p); else crate_list(p); }
}

static std::string result_label(Plugin *p, int idx) {
    const cd::Record e = result_at(p, idx);
    const std::string &t = e.r.title, &ch = e.channel, &yr = e.year, &du = e.duration;
    char num[16];
    std::snprintf(num, sizeof num, "%02d  ", idx + 1);
    std::string l = num + (t.empty() ? std::string("(untitled)") : t);
    if (!ch.empty()) l += " - " + ch;
    if (!yr.empty()) l += "  " + yr;
    if (!du.empty()) l += "  " + du;
    return l;
}

/* Same two-step protocol as the host's handle_play_result_index_locked(). */
static bool play_record(Plugin *p, const cd::Record &rec) {
    if (rec.r.empty()) return false;
    LOG("play_result prev_stream_status=%s prev_stream_url=%s\n", core_get(p, "stream_status").c_str(), core_get(p, "stream_url").c_str());
    p->now = rec;
    p->hold = p->sync;
    p->sync_started = false;
    core_set(p, "hold_start", p->hold ? "1" : "0");
    core_set(p, "stream_provider", rec.provider.empty() ? "youtube" : rec.provider.c_str());
    core_set(p, "stream_url", rec.r.url.c_str());
    return true;
}
static bool play_result(Plugin *p, int idx) {
    if (!play_record(p, result_at(p, idx))) return false;
    p->crate_play = p->view == VIEW_CRATE;
    if (p->view == VIEW_SEARCH) core_set(p, "cratedig_result_index", std::to_string(idx).c_str());
    return true;
}
static bool on_deck(Plugin *p) { return !core_get(p, "stream_url").empty(); }
/* the row the record on the deck is in, or -1 */
static int current_result(Plugin *p) {
    if (!on_deck(p)) return -1;
    if (p->view != VIEW_SEARCH) {
        for (size_t i = 0; i < p->list.size(); ++i) if (p->list[i].r.url == p->now.r.url) return (int)i;
        return -1;
    }
    const int i = std::atoi(core_get(p, "cratedig_result_index").c_str());
    return core_get_idx(p, "search_result_url_%d", i) == p->now.r.url ? i : -1;
}
/* what the star is about: the record on the deck; with an empty deck, the record the pads came from, else the last one played */
static cd::Record star_target(Plugin *p) {
    const cd::Recipe r = !p->recall.empty() ? p->recall : p->session ? p->session->recipe() : cd::Recipe();
    if (!on_deck(p) && !r.empty() && r.url != p->now.r.url) {
        const int i = crate_find(p, r.url);
        if (i >= 0) return p->crate[(size_t)i];
        cd::Record e;
        e.provider = r.url.compare(0, 8, "file:///") == 0 ? "file" : "youtube";
        e.r = r;
        const int sec = p->session && p->session->ready() ? (int)p->session->duration() : 0;
        char b[16];
        std::snprintf(b, sizeof b, "%d:%02d", sec / 60 % 1000, sec % 60);
        if (sec > 0) e.duration = b;
        return e;
    }
    cd::Record e = p->now;
    if (!e.r.empty()) e.r.note = full_title(e) + (e.year.empty() ? "" : " (" + e.year + ")") + "\n" + e.r.url;
    if (!r.empty() && r.url == e.r.url) e.r.cuts = r.cuts;
    return e;
}

/* channels.txt: one channel per line, "link-or-@handle-or-UC-id | Name". A leading "any =" or "2020s =" (the old
 * channels.txt of PR #21, where the DECADE stepper picked the channel) is ignored. Reread when the file changes. */
static void load_channels(Plugin *p) {
    if (p->channels_path.empty()) return;
    struct stat sb;
    time_t mt = stat(p->channels_path.c_str(), &sb) == 0 ? sb.st_mtime : 0;
    if (mt == p->channels_mtime) return;
    p->channels_mtime = mt;
    p->channels.clear();
    if (FILE *f = std::fopen(p->channels_path.c_str(), "r")) {
        char line[512];
        while (std::fgets(line, sizeof line, f) && p->channels.size() < CHANNELS_MAX) {
            std::string l = line;
            while (!l.empty() && std::isspace((unsigned char)l.back())) l.pop_back();
            size_t b = l.find_first_not_of(" \t");
            if (b == std::string::npos || l[b] == '#') continue;
            l = l.substr(b);
            size_t eq = l.find('=');
            if (eq != std::string::npos && eq <= 5 && (l.compare(0, 3, "any") == 0 || std::isdigit((unsigned char)l[0])))
                l = l.substr(eq + 1);
            std::string name;
            size_t bar = l.find('|');
            if (bar != std::string::npos) { name = l.substr(bar + 1); l = l.substr(0, bar); }
            auto trim = [](std::string &t) {
                while (!t.empty() && std::isspace((unsigned char)t.back())) t.pop_back();
                size_t s0 = t.find_first_not_of(" \t");
                t = s0 == std::string::npos ? std::string() : t.substr(s0);
            };
            trim(l); trim(name);
            if (l.empty()) continue;
            if (name.empty()) name = l;
            p->channels.push_back({l, name});
        }
        std::fclose(f);
    }
    if (p->chan >= (int)p->channels.size()) p->chan = 0;
    LOG("channels.txt: %zu channels\n", p->channels.size());
}

static void do_search(Plugin *p, bool find);

static bool is_key(int i) { return PARAMS[i].key[0] == 'k' && PARAMS[i].key[1] == '_'; }
static void type_key(Plugin *p, const char *k) {
    if (!std::strcmp(k, "back")) { if (!p->query.empty()) p->query.pop_back(); }
    else if (!std::strcmp(k, "clear")) p->query.clear();
    else if (!std::strcmp(k, "hide")) p->kb = false;
    else if (!std::strcmp(k, "send")) { p->kb = false; do_search(p, true); }
    else if (!std::strcmp(k, "space")) { if (!p->query.empty() && p->query.back() != ' ' && p->query.size() < QUERY_MAX) p->query += ' '; }
    else if (k[0] && !k[1] && p->query.size() < QUERY_MAX) p->query += (char)std::tolower((unsigned char)k[0]);
}

/* find=false: the FILTERS tab, always a Discogs dig on the five filters. find=true: the SOURCES tab, which also sends the source,
 * the typed text and the chosen channel (the daemon routes on "source"; for Discogs the text joins the filters). */
static void library_ask(Plugin *p) {
    cd::LibraryQuery q;
    q.genre = dim_value(p, DIM_GENRE); q.style = dim_value(p, DIM_STYLE); q.decade = dim_value(p, DIM_DECADE);   /* a file has no country */
    q.text = p->query;
    q.min_len = MIN_LENS[p->min_len] * 60; q.max_len = MAX_LENS[p->max_len] * 60;
    p->lib_query = q;
    p->lib_ask = p->lib_wait = p->lib_on = true;
}
static void do_search(Plugin *p, bool find) {
    int src = find || p->source == SRC_LIBRARY ? p->source : SRC_DISCOGS;   /* with LIBRARY picked, the filters dig in it from every tab */
    std::string q = find ? p->query : std::string();
    while (!q.empty() && q.back() == ' ') q.pop_back();
    p->view = src == SRC_CRATE ? VIEW_CRATE : src == SRC_LIBRARY ? VIEW_LIBRARY : VIEW_SEARCH;
    if (src == SRC_LIBRARY) { p->page = 0; library_ask(p); return; }
    if (p->view == VIEW_CRATE) { p->page = 0; p->crate_query = q; crate_list(p); return; }   /* the crate is here: nothing to ask the daemon */
    if (!p->core) return;
    std::string chan = src == SRC_CHANNEL && p->chan < (int)p->channels.size() ? p->channels[p->chan].link : std::string();
    std::string json = std::string("{\"genre\":\"") + json_escape(dim_value(p, DIM_GENRE)) +
                       "\",\"style\":\"" + json_escape(dim_value(p, DIM_STYLE)) +
                       "\",\"decade\":\"" + json_escape(dim_value(p, DIM_DECADE)) +
                       "\",\"country\":\"" + json_escape(dim_value(p, DIM_COUNTRY)) +
                       "\",\"source\":\"" + SOURCE_NAMES[src] + "\",\"query\":\"" + json_escape(q.c_str()) +
                       "\",\"channel\":\"" + json_escape(chan.c_str()) +
                       "\",\"min_len\":" + std::to_string(MIN_LENS[p->min_len] * 60) + ",\"max_len\":" + std::to_string(MAX_LENS[p->max_len] * 60) +
                       ",\"music\":" + (p->music ? "1" : "0") + "}";
    p->page = 0;
    p->searched_source = src;
    LOG("search pressed: prev_search_status=%s stream_status=%s stream_url=%s filter=%s\n",
        core_get(p, "search_status").c_str(), core_get(p, "stream_status").c_str(),
        core_get(p, "stream_url").c_str(), json.c_str());
    core_set(p, "cratedig_filter", json.c_str());
}

/* MPC Play releases a buffered track (or resumes a paused one); MPC Stop pauses it. */
static void transport_edge_locked(Plugin *p, bool playing) {
    std::string st = core_get(p, "stream_status");
    LOG("transport %s: hold=%d stream_status=%s\n", playing ? "play" : "stop", p->hold, st.c_str());
    if (playing) {
        if (p->hold) {
            p->hold = false;
            p->sync_started = true;
            core_set(p, "hold_start", "0");
        } else if (st == "paused") {
            core_set(p, "play_pause_toggle", "1");
        }
    } else if (!p->hold && (st == "streaming" || st == "buffering")) {
        core_set(p, "play_pause_toggle", "1");
    }
}

/* the SAMPLE tab's pad lengths, in beats: half a bar .. 8 bars */
static const int PAD_BEATS[] = {2, 4, 8, 16, 32};
static const int NPAD_BEATS = 5;
static int pad_len_index(Plugin *p) {
    const int b = p->session ? p->session->lengthBeats(p->pad_sel) : 16;
    int best = 0;
    for (int k = 1; k < NPAD_BEATS; ++k) if (std::abs(PAD_BEATS[k] - b) < std::abs(PAD_BEATS[best] - b)) best = k;
    return best;
}

/* ---- dig presets: the filters, FIND's settings and the SAMPLE tab's switches, by name ------------------------------------------- */
static std::map<std::string, std::string> settings_now(Plugin *p) {
    std::map<std::string, std::string> v;
    v["genre"] = dim_value(p, DIM_GENRE); v["style"] = dim_value(p, DIM_STYLE); v["decade"] = dim_value(p, DIM_DECADE);
    v["region"] = dim_value(p, DIM_REGION); v["country"] = dim_value(p, DIM_COUNTRY);
    v["source"] = SOURCE_NAMES[p->source];
    v["channel"] = p->source == SRC_CHANNEL && p->chan < (int)p->channels.size() ? p->channels[(size_t)p->chan].link : "";
    v["min_len"] = std::to_string(MIN_LENS[p->min_len]); v["max_len"] = std::to_string(MAX_LENS[p->max_len]);
    v["music"] = p->music ? "1" : "0";
    v["text"] = p->query;
    v["auto_chop"] = p->auto_dig ? "1" : "0"; v["bpm_sync"] = p->tempo_lock ? "1" : "0"; v["choke"] = p->choke ? "1" : "0";
    v["start_on"] = std::to_string(p->quantize);
    return v;
}
static void preset_apply(Plugin *p, const cd::Preset &q) {
    auto get = [&](const char *k, std::string &out) { auto it = q.v.find(k); if (it == q.v.end()) return false; out = it->second; return true; };
    std::string t;
    const struct { int d; const char *k; } DIMS[NDIMS] = {{DIM_GENRE, "genre"}, {DIM_STYLE, "style"}, {DIM_DECADE, "decade"}, {DIM_REGION, "region"}, {DIM_COUNTRY, "country"}};
    for (const auto &m : DIMS) {   /* in this order: the style list follows the genre, the countries the region */
        if (!get(m.k, t)) continue;
        int at = 0;
        const int was = p->dim[m.d], n = dim_count(p, m.d);
        for (int i = 0; i < n; ++i) { p->dim[m.d] = i; if (t == dim_value(p, m.d)) { at = i; break; } }
        p->dim[m.d] = was;
        set_dim(p, m.d, at);
    }
    if (get("source", t)) for (int i = 0; i < NSOURCES; ++i) if (t == SOURCE_NAMES[i]) set_source(p, i);
    if (get("channel", t) && !t.empty()) for (size_t i = 0; i < p->channels.size(); ++i) if (p->channels[i].link == t) p->chan = (int)i;
    if (get("min_len", t)) for (int i = 0; i < NMIN_LENS; ++i) if (t == std::to_string(MIN_LENS[i])) p->min_len = i;
    if (get("max_len", t)) for (int i = 0; i < NMAX_LENS; ++i) if (t == std::to_string(MAX_LENS[i])) p->max_len = i;
    if (get("music", t)) p->music = t == "1";
    if (get("text", t)) p->query = t.substr(0, QUERY_MAX);
    if (get("auto_chop", t)) p->auto_dig = t == "1";
    if (get("bpm_sync", t)) p->tempo_lock = t == "1";
    if (get("choke", t)) p->choke = t == "1";
    if (get("start_on", t)) p->quantize = t == "1" ? 1 : t == "2" ? 2 : 0;
}
static bool preset_is(const cd::Preset &q, const std::map<std::string, std::string> &now) {   /* do the settings it names stand as it has them? */
    for (const auto &kv : q.v) { auto it = now.find(kv.first); if (it != now.end() && it->second != kv.second) return false; }
    return true;
}
static int preset_index(Plugin *p) {   /* 1.. for the chosen one, 0 for none */
    if (!p->preset_name.empty()) for (size_t i = 0; i < p->presets.size(); ++i) if (p->presets[i].name == p->preset_name) return (int)i + 1;
    return 0;
}
static void preset_pick(Plugin *p, int i) {
    p->del_at = 0;
    if (i < 1 || i > (int)p->presets.size()) { p->preset_name.clear(); return; }
    p->preset_name = p->presets[(size_t)i - 1].name;
    preset_apply(p, p->presets[(size_t)i - 1]);
    LOG("preset '%s'\n", p->preset_name.c_str());
}
static std::string preset_title(Plugin *p) {   /* a name from what it digs: "ACID HOUSE 1990S GERMANY", "YOUTUBE AMEN BREAK" */
    std::string t;
    auto put = [&](const std::string &x) { if (!x.empty() && x != "Any") t += (t.empty() ? "" : " ") + x; };
    if (p->source == SRC_CHANNEL && p->chan < (int)p->channels.size()) put(p->channels[(size_t)p->chan].name);
    else if (p->source == SRC_YOUTUBE) put("YOUTUBE");
    else {   /* the filters: FILTERS digs Discogs with them whatever the source */
        put(dim_value(p, DIM_STYLE)[0] ? dim_value(p, DIM_STYLE) : dim_value(p, DIM_GENRE));
        put(dim_value(p, DIM_DECADE));
        put(dim_value(p, DIM_COUNTRY)[0] ? dim_value(p, DIM_COUNTRY) : dim_value(p, DIM_REGION));
        if (t.empty() && p->source == SRC_CRATE) put("MY CRATE");
        if (p->source == SRC_LIBRARY) t = t.empty() ? "LIBRARY" : "LIBRARY " + t;
    }
    put(p->query);
    return t.empty() ? "ANYTHING" : upper(t).substr(0, 40);
}
static const long long DEL_MS = 3000;
static const int MENU_SLOTS = cd::PresetBook::MAX + 64;   /* the user's and the factory's; fixed for good: it is the parameter's range */

static int stepper_count(Plugin *p, int i) {
    if (i == P_PRESET) return (int)p->presets.size() + 1;
    if (i == P_PAD_SEL) return cd::NPADS;
    if (i == P_PAD_LEN) return NPAD_BEATS;
    if (i == P_QUANTIZE || i == P_PAD_MODE) return 3;
    if (i == P_BASE_NOTE) return 128;
    if (i == P_PAGE) return page_count(p);
    if (i == P_SOURCE) return NSOURCES;
    if (i == P_CHANNEL) return p->channels.empty() ? 1 : (int)p->channels.size();
    if (i == P_MIN_LEN) return NMIN_LENS;
    if (i == P_MAX_LEN) return NMAX_LENS;
    if (i == P_MUSIC) return 2;
    return dim_count(p, i);
}
static int stepper_index(Plugin *p, int i) {
    if (i == P_PRESET) return preset_index(p);
    if (i == P_PAD_SEL) return p->pad_sel;
    if (i == P_PAD_LEN) return pad_len_index(p);
    if (i == P_QUANTIZE) return p->quantize;
    if (i == P_PAD_MODE) return p->pad_modes[p->pad_sel];
    if (i == P_BASE_NOTE) return p->pad_notes[p->pad_sel];
    if (i == P_PAGE) return p->page;
    if (i == P_SOURCE) return p->source;
    if (i == P_CHANNEL) return p->chan;
    if (i == P_MIN_LEN) return p->min_len;
    if (i == P_MAX_LEN) return p->max_len;
    if (i == P_MUSIC) return p->music ? 1 : 0;
    return i >= 0 && i < NDIMS ? p->dim[i] : 0;
}
static void stepper_set(Plugin *p, int i, int v) {
    auto clampi = [](int x, int lo, int hi) { return x < lo ? lo : x > hi ? hi : x; };
    if (i == P_PRESET) { if (v != preset_index(p)) preset_pick(p, v); return; }   /* an echo of the chosen one changes nothing */
    if (i == P_PAD_SEL) { p->pad_sel = clampi(v, 0, cd::NPADS - 1); return; }
    if (i == P_PAD_LEN) { if (p->session && v != pad_len_index(p)) p->session->setLength(p->pad_sel, PAD_BEATS[clampi(v, 0, NPAD_BEATS - 1)]); return; }
    if (i == P_QUANTIZE) { p->quantize = clampi(v, 0, 2); return; }
    if (i == P_PAD_MODE) { p->pad_modes[p->pad_sel] = clampi(v, 0, 2); return; }
    if (i == P_BASE_NOTE) { cd::set_pad_note(p->pad_notes, p->pad_sel, clampi(v, 0, 127)); return; }
    if (i == P_PAGE) {
        int n = page_count(p);
        p->page = v < 0 ? 0 : v > n - 1 ? n - 1 : v;
    } else if (i == P_SOURCE) {
        set_source(p, v < 0 ? 0 : v > NSOURCES - 1 ? NSOURCES - 1 : v);
    } else if (i == P_CHANNEL) {
        int n = stepper_count(p, i);
        p->chan = v < 0 ? 0 : v > n - 1 ? n - 1 : v;
    } else if (i == P_MIN_LEN) {
        p->min_len = v < 0 ? 0 : v > NMIN_LENS - 1 ? NMIN_LENS - 1 : v;
    } else if (i == P_MAX_LEN) {
        p->max_len = v < 0 ? 0 : v > NMAX_LENS - 1 ? NMAX_LENS - 1 : v;
    } else if (i == P_MUSIC) {
        p->music = v > 0;
    } else {
        set_dim(p, i, v);
    }
}

/* ---- status text: say what actually went wrong -------------------------------------------------
 * The core keeps the cause (search_error, and yt-dlp's own words for a failed resolve); the readouts used to show
 * only its status code ("ERROR", "NO_RESULTS", "EOF"). */
static bool has(const std::string &hay, const char *needle) {
    std::string h = hay, n = needle;
    for (auto &c : h) c = (char)std::tolower((unsigned char)c);
    for (auto &c : n) c = (char)std::tolower((unsigned char)c);
    return h.find(n) != std::string::npos;
}

static std::string clip(const std::string &s, size_t n) {
    return s.size() <= n ? s : s.substr(0, n - 3) + "...";
}

/* yt-dlp reports "ERROR: [youtube] abc123: Video unavailable. ...": drop the prefix and the id. */
static std::string tidy_error(std::string e) {
    if (e.compare(0, 7, "ERROR: ") == 0) e.erase(0, 7);
    if (!e.empty() && e[0] == '[') {
        size_t colon = e.find(": ");
        if (colon != std::string::npos) e.erase(0, colon + 2);
    }
    return e;
}

/* STATUS is 170 px wide: a short, specific label for why a stream failed (empty = no known failure). */
static std::string stream_failure(const std::string &err, bool dead) {
    if (err.empty()) return dead ? "UNAVAILABLE" : "";
    if (has(err, "yt-dlp is unavailable")) return "YT-DLP MISSING";
    if (has(err, "private")) return "PRIVATE VIDEO";
    if (has(err, "removed") || has(err, "been deleted") || has(err, "terminated")) return "VIDEO REMOVED";
    if (has(err, "copyright")) return "COPYRIGHT";
    if (has(err, "your country") || has(err, "geo")) return "REGION BLOCKED";
    if (has(err, "confirm your age") || has(err, "age-restricted") || has(err, "sign in") ||
        has(err, "inappropriate for some")) return "AGE / LOGIN";
    if (has(err, "429") || has(err, "too many requests")) return "RATE LIMITED";
    if (has(err, "timed out") || has(err, "timeout")) return "TIMED OUT";
    if (has(err, "name or service") || has(err, "name resolution") || has(err, "unreachable") ||
        has(err, "urlopen") || has(err, "connection")) return "NO NETWORK";
    if (dead || has(err, "unavailable") || has(err, "not available")) return "UNAVAILABLE";
    return "RESOLVE FAILED";
}

static std::string stream_text(Plugin *p) {
    std::string st = core_get(p, "stream_status");
    if (st == "eof" || st == "unavailable") {
        std::string why = stream_failure(core_get(p, "stream_error"), st == "unavailable");
        return why.empty() ? "TRACK ENDED" : why;
    }
    return upper(st);
}

/* SEARCH readout: progress, the result count, or the cause. Search causes arrive from the core already worded for
 * this line ("Discogs rejected the token (HTTP 401)", "No playable video in 12 releases tried, ..."). */
static std::string search_text(Plugin *p) {
    if (!p->notice.empty() && now_ms() < p->notice_at) return p->notice;
    if (p->view == VIEW_LIBRARY) {
        const std::string scan = p->lib_scan > 0 ? " - SCANNING " + std::to_string(p->lib_scan) : p->lib_scan == 0 ? " - SCANNING" : "";
        if (!p->lib_size) return p->lib_scan >= 0 ? "LIBRARY" + scan : p->lib_wait ? "LIBRARY..." : "NO MUSIC FOUND ON YOUR DRIVES";
        if (p->lib_wait) return "LIBRARY...";
        return "LIBRARY - " + (p->lib_total ? std::to_string(p->list.size()) + " OF " + std::to_string(p->lib_total) : std::string("NO MATCH")) + scan;
    }
    if (p->view == VIEW_CRATE) {
        const size_t n = p->list.size();
        if (p->crate.empty()) return "CRATE EMPTY - STAR A RECORD TO KEEP IT";
        if (!p->crate_query.empty()) return clip("MY CRATE - " + std::to_string(n) + " WITH " + upper(p->crate_query), 46);
        return "MY CRATE - " + std::to_string(n) + (n == 1 ? " RECORD" : " RECORDS");
    }
    std::string st = core_get(p, "search_status");
    if (st == "done") {
        std::string n = core_get(p, "search_count"), ms = core_get(p, "search_elapsed_ms");
        char s[48];
        std::snprintf(s, sizeof s, "DONE - %s RESULTS IN %.1fS", n.c_str(), std::atof(ms.c_str()) / 1000.0);
        return s;
    }
    if (st == "searching") return std::string("SEARCHING ") + upper(SOURCE_NAMES[p->searched_source]) + "...";
    if (st == "queued") return "QUEUED - PREVIOUS SEARCH STILL RUNNING";
    if (st == "error" || st == "no_results") {
        std::string e = core_get(p, "search_error");
        if (!e.empty()) return clip(upper(e), 46);
        return st == "error" ? "SEARCH ERROR" : "NO RESULTS";
    }
    return upper(st);
}

/* NOW PLAYING: the track, or when its stream failed, the track and yt-dlp's reason. */
static std::string now_playing_text(Plugin *p) {
    const std::string &t = p->now.r.title, title = full_title(p->now);
    std::string st = core_get(p, "stream_status");
    std::string err = st == "eof" || st == "unavailable" ? tidy_error(core_get(p, "stream_error")) : std::string();
    if (err.empty()) return title;
    return clip(t, 28) + "  |  " + clip(err, 52);
}

/* ---- SAMPLE tab text ---------------------------------------------------------------------------- */
static std::string note_name(int n) {
    static const char *const N[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    return std::string(N[((n % 12) + 12) % 12]) + std::to_string(n / 12 - 2);   /* the MPC's octaves: 36 = C1 */
}
static std::string beats_text(int beats) {
    if (beats == 2) return "1/2 BAR";
    if (beats == 4) return "1 BAR";
    return std::to_string(beats / 4) + " BARS";
}
static std::string mmss(double t) {
    char b[24];
    std::snprintf(b, sizeof b, "%d:%04.1f", (int)t / 60, t - 60 * (int)(t / 60));
    return b;
}
static std::string pad_text(Plugin *p, int k) {   /* a pad's caption: "BREAKDOWN 4 BAR C#m" (the longest just fits) */
    if (!p->session || !p->session->ready()) return "";
    const std::vector<cd::Pad> pads = p->session->pads();
    if (k >= (int)pads.size()) return "";
    const cd::Pad &q = pads[(size_t)k];
    std::string t = std::string(cd::role_name(q.role));
    if (q.mod == cd::MOD_REVERSE) t += " REV";
    if (q.mod == cd::MOD_SLOW) t += " SLOW";
    std::string len = beats_text(p->session->lengthBeats(k));
    if (len.back() == 'S') len.pop_back();
    t += " " + len;
    const std::string key = cd::key_name(q.key);
    if (!key.empty()) t += " " + key;
    return t;
}
static std::string sample_status_text(Plugin *p) {
    if (p->learning) return "LEARN: HIT THE PAD FOR PAD " + std::to_string(p->pad_sel + 1);
    if (!p->session) return "PREPARING ENGINE";
    const std::string s = p->session->status();
    if (!s.empty()) {
        const bool next = p->session->ready() && p->session->prepared(p->next_url) && s.size() > 5 && s.compare(s.size() - 5, 5, "READY") == 0;
        return clip(next ? s + ", NEXT TOO" : s, 46);
    }
    return on_deck(p) ? "TAP CHOP TO MAKE PADS" : "PLAY A RECORD TO CHOP IT";
}
static std::string sel_text(Plugin *p) {
    if (!p->session || !p->session->ready()) return "PAD " + std::to_string(p->pad_sel + 1);
    const std::vector<cd::Pad> pads = p->session->pads();
    if (p->pad_sel >= (int)pads.size()) return "";
    const cd::Pad &q = pads[(size_t)p->pad_sel];
    const cd::Analysis a = p->session->analysis();
    char b[96];
    const double len = q.end - q.start;
    const double bpm = len > 0 ? p->session->lengthBeats(p->pad_sel) * 60.0 / len : 0;
    std::snprintf(b, sizeof b, "PAD %d  %s - %s  %.1f BPM  %s", p->pad_sel + 1, mmss(q.start).c_str(), mmss(q.end).c_str(), bpm,
                  cd::key_name(q.key).c_str());
    (void)a;
    return b;
}

static std::string display(Plugin *p, int i) {
    switch (PARAMS[i].type) {
    case T_STEPPER:
        if (i == P_PRESET) {
            const int k = preset_index(p);
            if (k && now_ms() - p->del_at < DEL_MS) return "TAP DELETE AGAIN";
            if (!k) return "NO PRESET";
            return p->preset_name + (preset_is(p->presets[(size_t)k - 1], settings_now(p)) ? "" : " *");   /* changed since */
        }
        if (i == P_PAD_SEL) return "PAD " + std::to_string(p->pad_sel + 1);
        if (i == P_PAD_LEN) return beats_text(PAD_BEATS[pad_len_index(p)]);
        if (i == P_QUANTIZE) { static const char *const Q[3] = {"OFF", "BEAT", "BAR"}; return Q[p->quantize]; }
        if (i == P_PAD_MODE) { static const char *const M[3] = {"ONE SHOT", "HOLD", "LOOP"}; return M[p->pad_modes[p->pad_sel]]; }
        if (i == P_BASE_NOTE) return "PAD " + std::to_string(p->pad_sel + 1) + "  " + note_name(p->pad_notes[p->pad_sel]);
        if (i == P_PAGE) {
            char s[32];
            std::snprintf(s, sizeof s, "PAGE %d / %d", p->page + 1, page_count(p));
            return s;
        } else if (i == P_SOURCE) {
            return p->source == SRC_CRATE ? "MY CRATE" : upper(SOURCE_NAMES[p->source]);
        } else if (i == P_MIN_LEN || i == P_MAX_LEN) {
            int m = i == P_MIN_LEN ? MIN_LENS[p->min_len] : MAX_LENS[p->max_len];
            return m ? std::to_string(m) + " MIN" : std::string("ANY");
        } else if (i == P_MUSIC) {
            return p->music ? "ON" : "OFF";
        } else if (i == P_CHANNEL) {
            if (p->channels.empty()) return "NONE - SEE CHANNELS.TXT";
            return clip(upper(p->channels[p->chan].name), 40);
        } else {
            const char *v = dim_value(p, i);
            return v[0] ? upper(v) : std::string("ANY");
        }
    case T_OPTION: return p->kb ? "ON" : "OFF";
    case T_FLOAT: {
        char s[16];
        if (i == P_PITCH) std::snprintf(s, sizeof s, "%+.1f%%", p->pitch * (p->x2 ? 16.0f : 8.0f));
        else std::snprintf(s, sizeof s, "%.2f", p->gain);
        return s;
    }
    case T_TOGGLE:
        if (i == P_SKIN) return p->skin ? "DECK" : "SAMPLER";
        if (i == P_AUTO_DIG) return p->auto_dig ? "ON" : "OFF";
        if (i == P_BITS24) return p->bits24 ? "24-BIT" : "16-BIT";
        if (i == P_TEMPO_LOCK) return p->tempo_lock ? "ON" : "OFF";
        if (i == P_CHOKE) return p->choke ? "ON" : "OFF";
        if (i == P_STAR) return crate_find(p, star_target(p).r.url) >= 0 ? "ON" : "OFF";
        if (i == P_EXP_PAD) return (p->exp_mask >> p->pad_sel) & 1 ? "ENABLED" : "DISABLED";
        if (i >= P_EXP_1 && i <= P_EXP_8) return (p->exp_mask >> (i - P_EXP_1)) & 1 ? "ON" : "OFF";
        return p->x2 ? "16%" : "8%";
    case T_ANIM: return "";   /* moves many times a second: no text, so no display updates */
    case T_SLOT: {
        int idx = p->page * SLOTS + (i - P_RESULT_1);
        return idx < result_count(p) ? result_label(p, idx) : std::string();
    }
    case T_READOUT:
        if (i == P_STATUS) return p->core ? stream_text(p) : (p->engine_error.empty() ? std::string("PREPARING ENGINE") : p->engine_error);
        if (i == P_SYNC_STATE) return p->sync ? "SYNC ON" : "SYNC OFF";
        if (i == P_TIME) return core_get(p, "playback_time");
        if (i == P_SEARCH_STATUS) return search_text(p);
        if (i == P_SAMPLE_STATUS) return sample_status_text(p);
        if (i >= P_PAD_INFO_1 && i <= P_PAD_INFO_8) return pad_text(p, i - P_PAD_INFO_1);
        if (i == P_SEL_INFO) return sel_text(p);
        if (i == P_QUERY) return p->query.empty() ? std::string(p->kb ? "_" : "TAP TO TYPE") : upper(p->query) + (p->kb ? "_" : "");
        if (i == P_NOW_PLAYING) {
            return on_deck(p) ? now_playing_text(p) : full_title(star_target(p));   // stopped: still the record the pads came from
        }
        return "";
    default:
        return "";
    }
}

/* ---- the engine bundle: where bin/yt-dlp, bin/python3, bin/ffmpeg live --------------------------------------------------------------- */
static bool can_run(const std::string &d) {
    return !d.empty() && access((d + "/bin/yt-dlp").c_str(), X_OK) == 0 && access((d + "/bin/python3").c_str(), X_OK) == 0;
}
static bool exists(const std::string &d) {
    struct stat sb;
    return !d.empty() && stat((d + "/bin/yt-dlp").c_str(), &sb) == 0;
}
/* Runs a program without fork() (posix_spawnp) and waits for it. */
static bool run(std::vector<std::string> args) {
    std::vector<char *> argv;
    for (auto &a : args) argv.push_back(const_cast<char *>(a.c_str()));
    argv.push_back(nullptr);
    pid_t pid;
    if (posix_spawnp(&pid, argv[0], nullptr, nullptr, argv.data(), environ) != 0) return false;
    int st = 0;
    while (waitpid(pid, &st, 0) < 0) if (errno != EINTR) return false;
    return WIFEXITED(st) && WEXITSTATUS(st) == 0;
}
/* Runs a program the engine bundle holds (ffmpeg) and waits: no fork(), and without LD_PRELOAD (a Force's MockbaMod hook is for MPC). */
static bool run_engine(std::vector<std::string> args) {
    std::vector<char *> argv, env;
    for (auto &a : args) argv.push_back(const_cast<char *>(a.c_str()));
    argv.push_back(nullptr);
    for (char **e = environ; e && *e; ++e) if (std::strncmp(*e, "LD_PRELOAD=", 11) != 0) env.push_back(*e);
    env.push_back(nullptr);
    pid_t pid;
    if (posix_spawn(&pid, argv[0], nullptr, nullptr, argv.data(), env.data()) != 0) return false;
    int st = 0;
    while (waitpid(pid, &st, 0) < 0) if (errno != EINTR) return false;
    return WIFEXITED(st) && WEXITSTATUS(st) == 0;
}

/* The deck skin's centre label is the record's cover: fetched, cropped square, shrunk to 16 x 16 (cells, as art_index swatches), and its
 * colours vote for the label tint (label_tints.h). Returns the tint, or -1 (cells untouched). (The skin shows the cover as cells because the
 * MPC reads a skin's image files once: a picture file changed later is never drawn, tested on a Live III.) Seconds of network: never on
 * the audio worker. */
static int fetch_cover(const std::string &engine, const std::string &url, unsigned short *cells) {
    const std::string tmp = "/tmp/cratedigger_cover_" + std::to_string(getpid());
    // the bundle's ffmpeg is static and cannot look up host names on the MPC: its Python fetches the picture (~0.2 s on a Live III)
    static const char *const fetch =
        "import sys,urllib.request\n"
        "r=urllib.request.Request(sys.argv[1],headers={'User-Agent':'CrateDigger/2 (MPC plugin)'})\n"
        "open(sys.argv[2],'wb').write(urllib.request.urlopen(r,timeout=8).read(4000000))\n";
    const bool ok = run_engine({engine + "/bin/python3/bin/python3.11", "-I", "-c", fetch, url, tmp + ".img"})
                 && run_engine({engine + "/bin/ffmpeg", "-nostdin", "-v", "error", "-i", tmp + ".img",
                                "-vf", "crop='min(iw,ih)':'min(iw,ih)',scale=16:16:flags=area", "-frames:v", "1",
                                "-f", "rawvideo", "-pix_fmt", "rgb24", "-y", tmp + ".rgb"});
    unsigned char px[ART_CELLS * 3];
    size_t got = 0;
    if (ok)
    {
        FILE *f = std::fopen((tmp + ".rgb").c_str(), "rb");
        got = f ? std::fread(px, 1, sizeof px, f) : 0;
        if (f) std::fclose(f);
    }
    std::remove((tmp + ".img").c_str());
    std::remove((tmp + ".rgb").c_str());
    if (got != sizeof px) return -1;
    for (int i = 0; i < ART_CELLS; ++i) cells[i] = art_index(px[i * 3], px[i * 3 + 1], px[i * 3 + 2]);
    return pick_tint(px, ART_CELLS);
}

/* The picture to take the label colour from: the Discogs cover, or the YouTube thumbnail of the video. */
static std::string cover_url(const cd::Record &e) {
    if (!e.art.empty()) return e.art;
    if (e.provider == "file") return "";
    const std::string &url = e.r.url;
    const size_t v = url.find("v=");
    if (v == std::string::npos) return "";
    std::string id = url.substr(v + 2, 11);
    for (char c : id) if (!std::isalnum((unsigned char)c) && c != '-' && c != '_') return "";
    return id.size() == 11 ? "https://i.ytimg.com/vi/" + id + "/mqdefault.jpg" : "";
}

/* Returns the folder holding bin/, or "" (error says why). Called on the worker thread: the copy can take seconds. */
static std::string locate_engine(std::string &error, bool &legacy) {
    legacy = false;
    const std::string old = "/sdcard/vst/cratedigger";   /* a 1.x install: it runs programs and the user's channels.txt is there */
    if (can_run(old)) { legacy = true; return old; }
    const std::string src = mpc::contentPath("engine");
    if (!exists(src)) { error = "ENGINE MISSING"; return ""; }
    if (can_run(src)) return src;
    LOG("the engine bundle in %s cannot run: %s\n", src.c_str(), engine_problem(src).c_str());
    /* An installer that unpacked without file modes leaves the programs at 0644: put the exec bits back where the bundle is (it then runs
     * from there, no copy), a drive that ignores chmod or is mounted noexec stays unrunnable and takes the copy below. */
    if (int n = restore_engine_modes(src)) {
        LOG("restored the exec bit on %d engine files in %s\n", n, src.c_str());
        if (can_run(src)) return src;
    }
    /* The plugin's drive cannot run programs (exFAT): keep a copy where it can. Stamped, so a new plugin version replaces it. */
    const std::string stamp = "engine-" CD_VERSION_TEXT;
    for (const char *base : {"/sdcard/vst/.cd-sdk", "/data/cratedigger", "/tmp/cratedigger"}) {
        std::string dest = std::string(base) + "/" + stamp;
        if (can_run(dest)) return dest;
        for (const std::string &old : other_engines(base, stamp)) {   /* over 100 MB each */
            LOG("removing the engine copy of another version: %s\n", old.c_str());
            run({"rm", "-rf", old});
        }
        if (!run({"mkdir", "-p", dest})) { LOG("cannot create %s\n", dest.c_str()); continue; }
        LOG("copying the engine bundle from %s to %s\n", src.c_str(), dest.c_str());
        if (!run({"cp", "-a", src + "/.", dest})) LOG("copying to %s failed\n", dest.c_str());
        else {
            restore_engine_modes(dest);   /* cp -a keeps whatever modes the source had */
            if (can_run(dest)) return dest;
            LOG("the copy in %s cannot run: %s\n", dest.c_str(), engine_problem(dest).c_str());
        }
        run({"rm", "-rf", dest});
    }
    error = "ENGINE NOT RUNNABLE";
    return "";
}

namespace {
mpc::PluginInfo makeInfo()
{
    mpc::PluginInfo i;
    i.name = CD_NAME;
    i.vendor = "sd88me";
    i.uniqueId = CD_FOURCC(CD_UID);
    i.version = CD_VERSION;
    i.isInstrument = true;
    i.numInputs = 0;
    i.numOutputs = 2;
    return i;
}
}

/* the sticky (lit) buttons: TRANSPORT SYNC, SOURCE x3, MUSIC ONLY. Their value is the state. */
static bool is_sticky(int i) {
    return i == P_SOURCE_CRATE || i == P_SOURCE_LIBRARY || i == P_TRANSPORT_SYNC || (i >= P_SOURCE_DISCOGS && i <= P_MUSIC_BTN) || i == P_SPEED_33 || i == P_SPEED_45;
}
static bool sticky_on(Engine *p, int i) {
    if (i == P_TRANSPORT_SYNC) return p->sync;
    if (i == P_MUSIC_BTN) return p->music;
    if (i == P_SOURCE_CRATE) return p->source == SRC_CRATE;
    if (i == P_SOURCE_LIBRARY) return p->source == SRC_LIBRARY;
    if (i == P_SPEED_33 || i == P_SPEED_45) return p->speed45 == (i == P_SPEED_45);
    return p->source == i - P_SOURCE_DISCOGS;
}

/* The deck skin's record turns only on a 64-bit (Gen2) MPC; a dragged tonearm seeks once it has rested this long. */
static const bool SPIN_RECORD = sizeof(void *) == 8;
static const long long ARM_REST_MS = 350;
static const float PITCH_DETENT = 0.012f;   // the pitch fader's centre click (plain -1..1)

/* the deck's playback rate: 33 or 45, times the pitch fader (+-8%, or +-16% with x2) */
static float rate_of(const Engine *p) {
    return (p->speed45 ? 1.35f : 1.0f) * (1.0f + p->pitch * (p->x2 ? 0.16f : 0.08f));
}

/* "m:ss" or "h:mm:ss" -> seconds (0 when it isn't a time) */
static int clock_seconds(const std::string &t) {
    int a = 0, b = 0, c = 0;
    const int n = std::sscanf(t.c_str(), "%d:%d:%d", &a, &b, &c);
    return n == 3 ? a * 3600 + b * 60 + c : n == 2 ? a * 60 + b : 0;
}

static_assert(MENU_SLOTS == 128, "the PRESET parameter's range");

class CrateDigger : public mpc::Plugin
{
public:
    CrateDigger() : mpc::Plugin(makeInfo())
    {
        int maxStyle = 1, maxCountry = 1;
        for (int g = 0; g < N_CRATEDIG_GENRES; ++g) maxStyle = std::max(maxStyle, styles_for_genre(CRATEDIG_GENRES[g])->n);
        for (int r = 0; r < N_CRATEDIG_REGIONS; ++r) maxCountry = std::max(maxCountry, N_COUNTRIES_BY_REGION[r]);
        for (int i = 0; i < NPARAMS; ++i)
        {
            const param_t &s = PARAMS[i];
            switch (s.type)
            {
            case T_STEPPER:
            {
                int mx = i == P_GENRE ? N_CRATEDIG_GENRES : i == P_STYLE ? maxStyle : i == P_DECADE ? N_CRATEDIG_DECADES
                       : i == P_REGION ? N_CRATEDIG_REGIONS : i == P_COUNTRY ? maxCountry : i == P_PAGE ? MAX_PAGES : i == P_PRESET ? MENU_SLOTS + 1 : i == P_SOURCE ? NSOURCES
                       : i == P_CHANNEL ? (int)CHANNELS_MAX : i == P_MIN_LEN ? NMIN_LENS : i == P_MAX_LEN ? NMAX_LENS
                       : i == P_PAD_SEL ? cd::NPADS : i == P_PAD_LEN ? NPAD_BEATS : i == P_QUANTIZE || i == P_PAD_MODE ? 3 : i == P_BASE_NOTE ? 128 : 2;
                addParam(mpc::intParam(s.key, s.name, 0, mx - 1, i == P_BASE_NOTE ? 36 : i == P_PAD_LEN ? 3 : i == P_MAX_LEN ? MAX_LEN_15 : 0));
                stepMax_[i] = mx - 1;
                break;
            }
            case T_FLOAT: addParam(mpc::floatParam(s.key, s.name, s.min, s.max, s.def, "", 2)); break;
            case T_READOUT: addParam(mpc::intParam(s.key, s.name, 0, 255, 0)); break;   // a counter: the text is the value text
            case T_LEVEL: addParam(mpc::intParam(s.key, s.name, 0, 10, 0)); break;      // output level meter: lamps lit, 0..10
            case T_ANIM:
            {   // moved by the plugin itself, many times a second or 256 at once: not for automation lanes
                mpc::Param pr = mpc::intParam(s.key, s.name, 0, (int)s.max, 0);
                pr.automatable = false;
                addParam(pr);
                break;
            }
            default: addParam(mpc::intParam(s.key, s.name, 0, 1, 0)); break;             // triggers, option, slots
            }
        }
        // the MPC's own PRESET menu: "Default" (it changes nothing) and a slot per saved dig preset. The number of slots is fixed when the plugin
        // loads; the names are asked for each time (cdDispatcher)
        addProgram("Default", {});
        for (int i = 0; i < MENU_SLOTS; ++i) addProgram("-", {});
        shown_.assign((size_t)NPARAMS, std::string());
        held_ = new std::atomic<bool>[(size_t)NPARAMS];
        release_ = new std::atomic<bool>[(size_t)NPARAMS];
        last_ = new float[(size_t)NPARAMS];
        for (int i = 0; i < NPARAMS; ++i) { held_[i].store(false); release_[i].store(false); last_[i] = 0.0f; }
        art_blank(e_.art);
        std::memset(e_.wave, 0, sizeof e_.wave);
        session_.reset(new cd::SampleSession(bank_));
        e_.session = session_.get();
        e_.api = move_plugin_init_v2(nullptr);
        skinFile_ = mpc::pluginFolder() + "/cratedigger-skin.txt";   // the skin switch: one setting for every instance and project
        e_.skin = readSkin();
        store(P_SKIN, (float)e_.skin);
        worker_ = std::thread(&CrateDigger::workerMain, this);
    }

    ~CrateDigger() override
    {
        quit_.store(true);
        if (worker_.joinable()) worker_.join();
        if (library_.joinable()) library_.join();   // the worker starts it
        if (scan_.joinable()) scan_.join();
        e_.session = nullptr;
        session_.reset();   // its thread stops before the pads' buffers go (bank_)
        if (coverThread_.joinable()) coverThread_.join();
        if (e_.core) e_.api->destroy_instance(e_.core);
        delete[] held_;
        delete[] release_;
        delete[] last_;
    }

    void reset() override { resync_.store(true); }

    // ---- the audio callback: copy from the ring, never wait ---------------------------------------------------------------------------
    void process(mpc::ProcessContext &ctx) override
    {
        if (ctx.numOutputs < 2 || !ctx.outputs) return;
        if (sync_.load())
        {
            const bool now = ctx.transport.valid && ctx.transport.playing;
            if (now != e_.transport_playing.load()) { e_.transport_playing.store(now); e_.transport_edge.store(now ? 1 : -1); }
        }
        const int n = ctx.numFrames;
        float pkL = 0.0f, pkR = 0.0f;
        uint32_t r = e_.rpos.load(), avail = e_.wpos.load() - r;
        float *l = ctx.outputs[0], *rr = ctx.outputs[1];
        const float rate = rate_.load(std::memory_order_relaxed);
        uint32_t used;
        if (rate == 1.0f)
        {   // the record at its own speed: the frames as they are
            frac_ = 0.0;
            for (int i = 0; i < n; ++i)
            {
                if ((uint32_t)i < avail)
                {
                    uint32_t k = (r + (uint32_t)i) & (RING - 1);
                    l[i] = e_.ring[k * 2] * (1.0f / 32768.0f);
                    rr[i] = e_.ring[k * 2 + 1] * (1.0f / 32768.0f);
                    pkL = std::max(pkL, std::fabs(l[i]));
                    pkR = std::max(pkR, std::fabs(rr[i]));
                }
                else l[i] = rr[i] = 0.0f;   // underrun: silence
            }
            used = (uint32_t)n < avail ? (uint32_t)n : avail;
        }
        else   // varispeed, as a turntable (varispeed.h)
            used = varispeed_read(e_.ring, RING - 1, r, avail, frac_, rate, l, rr, n, pkL, pkR);
        // the SAMPLE pads: the MPC's pads (each its own MIDI note) and the screen's
        {
            cd::PadPlayer::Event ev[64];
            int nev = 0;
            int notes[cd::NPADS];
            for (int k = 0; k < cd::NPADS; ++k) notes[k] = padNote_[k].load(std::memory_order_relaxed);
            for (int k = 0; k < ctx.numMidiEvents && nev < 64; ++k)
            {
                const mpc::MidiEvent &m = ctx.midi[k];
                if (!m.isNoteOn() && !m.isNoteOff()) continue;
                const int note = m.data[1];
                if (m.isNoteOn() && learn_.load(std::memory_order_relaxed)) { learn_.store(false); learned_.store(note); continue; }
                const int pad = cd::pad_for_note(notes, note);
                if (pad < 0) continue;
                cd::PadPlayer::Event &e = ev[nev++];
                e.offset = m.sampleOffset;
                e.pad = pad;
                e.on = m.isNoteOn();
                e.vel = m.data[2] / 127.0f;
                if (e.on) hitPad_.store(e.pad, std::memory_order_relaxed);   // the screen follows the pad you hit
            }
            cd::Clock clk;
            clk.valid = ctx.transport.valid && ctx.transport.tempoValid;
            clk.playing = ctx.transport.playing && ctx.transport.ppqValid;
            clk.bpm = ctx.transport.bpm;
            clk.ppq = ctx.transport.ppqPos;
            float *pl = ctx.outputs[0], *pr = ctx.outputs[1];
            const float g = gainNow_.load(std::memory_order_relaxed);
            player_.gain.store(g, std::memory_order_relaxed);
            player_.process(pl, pr, n, ctx.sampleRate, clk, ev, nev);
            for (int k = 0; k < n; ++k) { pkL = std::max(pkL, std::fabs(pl[k])); pkR = std::max(pkR, std::fabs(pr[k])); }
        }
        // the level meter: the block peak, falling away between blocks (read by the worker, which tells the host)
        peakL_.store(std::max(pkL, peakL_.load() * 0.96f));
        peakR_.store(std::max(pkR, peakR_.load() * 0.96f));
        e_.rpos.store(r + used);
    }

    // ---- parameters: a host change (touch, jog, Q-Link) arrives here --------------------------------------------------------------------
    void parameterChanged(int index, float plain) override
    {
        if (index < 0 || index >= NPARAMS) return;
        const param_t &s = PARAMS[index];
        std::lock_guard<std::mutex> lk(e_.lock);
        switch (s.type)
        {
        case T_STEPPER:
            if (index == P_GENRE && !loading_.load())
            {   // the host nudges parameter 0 to its top and straight back on every prepare: only a value that stays ~40 ms counts
                pendingGenre_ = stepTarget(index, plain);
                pendingAt_.store(nowMs());
                return;
            }
            if (index == P_PRESET && loading_.load()) return;   // a project carries its own settings: which preset they came from is not in it
            stepper_set(&e_, index, stepTarget(index, plain));
            dirty_.store(true);
            return;
        case T_OPTION: if (index == P_KB && !loading_.load()) e_.kb = plain > 0.5f; return;   // the popup keyboard is not part of a saved state
        case T_FLOAT:
        {
            if (index == P_PITCH)
            {
                // a centre click: within PITCH_DETENT of 0 it is 0 (the skin's green zero LED lights only there; the host is told on the
                // next pass). Smaller than a Q-Link tick (2/128), so a turn still moves it off 0.
                const float v = std::max(-1.0f, std::min(1.0f, plain));
                e_.pitch = std::fabs(v) < PITCH_DETENT ? 0.0f : v;
                rate_.store(rate_of(&e_));
                dirty_.store(true);
                return;
            }
            char b[32];
            e_.gain = plain;
            gainNow_.store(plain);   // the pads follow GAIN too
            std::snprintf(b, sizeof b, "%.3f", plain);
            core_set(&e_, "gain", b);
            return;
        }
        case T_SLOT:
        {   // a touch changes the row's value (it reads 1 while that row plays): play on any change
            const bool fire = std::fabs(plain - last_[index]) > 0.25f;
            last_[index] = plain;
            const int idx = e_.page * SLOTS + (index - P_RESULT_1);
            if (fire && !loading_.load() && idx < result_count(&e_)) play_result(&e_, idx);
            dirty_.store(true);
            return;
        }
        case T_TOGGLE:
            if (index == P_SKIN)
            {   // global, not part of a project: a project load leaves it alone (the worker re-asserts it)
                const int v = plain >= 0.5f ? 1 : 0;
                if (!loading_.load() && v != e_.skin) { e_.skin = v; skinDirty_.store(true); }
                return;
            }
            if (index == P_STAR)
            {
                if (loading_.load()) return;   // the crate is not part of a project
                const cd::Record t = star_target(&e_);
                const bool in = crate_find(&e_, t.r.url) >= 0, on = plain >= 0.5f;
                if (!t.r.empty() && in != on) e_.star_req.push_back({t, on});
                dirty_.store(true);
                return;
            }
            if (index == P_AUTO_DIG) { e_.auto_dig = plain >= 0.5f; dirty_.store(true); return; }
            if (index == P_EXP_PAD)
            {
                const unsigned bit = 1u << e_.pad_sel;
                e_.exp_mask = plain >= 0.5f ? (e_.exp_mask | bit) : (e_.exp_mask & ~bit);
                dirty_.store(true);
                return;
            }
            if (index == P_BITS24) { e_.bits24 = plain >= 0.5f; dirty_.store(true); return; }
            if (index == P_CHOKE) { e_.choke = plain >= 0.5f; player_.choke.store(e_.choke); dirty_.store(true); return; }
            if (index == P_TEMPO_LOCK) { e_.tempo_lock = plain >= 0.5f; player_.lock.store(e_.tempo_lock); dirty_.store(true); return; }
            if (index >= P_EXP_1 && index <= P_EXP_8)
            {
                const unsigned bit = 1u << (index - P_EXP_1);
                e_.exp_mask = plain >= 0.5f ? (e_.exp_mask | bit) : (e_.exp_mask & ~bit);
                dirty_.store(true);
                return;
            }
            e_.x2 = plain >= 0.5f;   // P_PITCH_X2: part of the project, like the fader
            rate_.store(rate_of(&e_));
            dirty_.store(true);
            return;
        case T_TRIGGER:
            if (is_sticky(index)) { stickyChanged(index, plain); return; }
            break;
        case T_ANIM:
            if (index == P_ARM && !loading_.load()) armMoved((int)std::lround(plain));
            return;
        default: return;
        }
        // momentary buttons: a rising edge fires once; the worker drops the value back to 0 (the echo of that is not a press)
        if (plain < 0.5f) { held_[index].store(false); return; }
        if (held_[index].exchange(true) || loading_.load()) return;
        release_[index].store(true);
        press(index);
    }

    bool formatValue(int index, float, std::string &out) override
    {
        if (index < 0 || index >= NPARAMS) return false;
        if (PARAMS[index].type == T_TRIGGER) { out = ""; return true; }
        std::lock_guard<std::mutex> lk(e_.lock);
        out = display(&e_, index);
        return true;
    }

    // ---- state ----------------------------------------------------------------------------------------------------------------------
    void saveExtraState(std::vector<uint8_t> &out) override
    {
        std::lock_guard<std::mutex> lk(e_.lock);
        std::string s = "pm=";
        for (int k = 0; k < 8; ++k) s += (char)('0' + e_.pad_modes[k]);
        s += ";pn=";
        for (int k = 0; k < 8; ++k) s += (k ? "," : "") + std::to_string(e_.pad_notes[k]);
        {   // the record the pads came from and where they sit in it, with its length first (it holds free text)
            const cd::Recipe r = !e_.recall.empty() ? e_.recall : session_ ? session_->recipe() : cd::Recipe();
            const std::string t = r.empty() ? "" : r.text();
            if (!t.empty() && t.size() < 8000) s += ";rc=" + std::to_string(t.size()) + ":" + t;
        }
        s += ";q=" + e_.query;
        out.assign(s.begin(), s.end());
    }
    void loadExtraState(const uint8_t *data, size_t size) override
    {
        if (!data || size < 2) return;
        std::lock_guard<std::mutex> lk(e_.lock);
        const char *c = reinterpret_cast<const char *>(data);
        if (size >= 12 && std::memcmp(c, "pm=", 3) == 0 && c[11] == ';')
        {   // each pad's mode, then the query
            for (int k = 0; k < 8; ++k) e_.pad_modes[k] = c[3 + k] >= '0' && c[3 + k] <= '2' ? c[3 + k] - '0' : 0;
            c += 12; size -= 12;
        }
        std::string rest(c, size);
        if (rest.compare(0, 3, "pn=") == 0)
        {   // each pad's note
            int v[8];
            const size_t end = rest.find(';');
            if (end == std::string::npos) return;
            if (std::sscanf(rest.c_str(), "pn=%d,%d,%d,%d,%d,%d,%d,%d;", v, v + 1, v + 2, v + 3, v + 4, v + 5, v + 6, v + 7) == 8)
                for (int k = 0; k < 8; ++k) e_.pad_notes[k] = std::max(0, std::min(127, v[k]));
            rest.erase(0, end + 1);
        }
        else
        {   // an earlier beta: one note, pad 1's, with the others counted up from it
            const int base = e_.pad_notes[e_.pad_sel];
            for (int k = 0; k < 8; ++k) e_.pad_notes[k] = std::min(127, base + k);
        }
        if (rest.compare(0, 3, "rc=") == 0)
        {   // the pads' record: the worker digs it again (a state without one leaves the pads alone)
            const size_t colon = rest.find(':');
            const size_t len = colon == std::string::npos || colon > 8 ? 0 : (size_t)std::max(0, std::atoi(rest.c_str() + 3));
            if (!len || len > 8000 || colon + 1 + len >= rest.size() || rest[colon + 1 + len] != ';') return;
            cd::Recipe r;
            if (cd::Recipe::parse(rest.substr(colon + 1, len), r)) e_.recall = r;
            rest.erase(0, colon + 1 + len + 1);
        }
        if (rest.compare(0, 2, "q=") != 0) return;
        e_.query = rest.substr(2, QUERY_MAX);
    }

    // A project saved by the 1.x wrapper build: "g=..;s=..;d=..;r=..;c=..;gain=..;src=..;ch=..;ml=..;xl=..;mu=..;q=..".
    bool loadLegacy(const char *data, size_t size)
    {
        if (!data || size == 0) return false;
        char s[320];
        const size_t n = std::min(size, sizeof s - 1);
        std::memcpy(s, data, n);
        s[n] = 0;
        int g = 0, st = 0, d = 0, r = 0, c = 0;
        float gn = 1.0f;
        int got = std::sscanf(s, "g=%d;s=%d;d=%d;r=%d;c=%d;gain=%f", &g, &st, &d, &r, &c, &gn);
        LOG("legacy effSetChunk '%s' parsed=%d\n", s, got);
        if (got < 5) return false;   // not one of ours: keep the current filters
        int src = SRC_DISCOGS, ch = 0, ml = 0, xl = 0, mu = 0;
        if (const char *tail = std::strstr(s, ";src=")) std::sscanf(tail, ";src=%d;ch=%d;ml=%d;xl=%d;mu=%d", &src, &ch, &ml, &xl, &mu);
        if (got < 6 || !(gn >= 0.0f && gn <= 4.0f)) gn = 1.0f;
        std::lock_guard<std::mutex> lk(e_.lock);
        e_.page = 0;
        e_.source = src < 0 || src >= NSOURCES ? SRC_DISCOGS : src;
        e_.chan = ch < 0 ? 0 : ch;
        e_.min_len = ml < 0 || ml >= NMIN_LENS ? 0 : ml;
        e_.max_len = xl < 0 || xl >= NMAX_LENS ? 0 : xl;
        e_.music = mu == 1;
        e_.query.clear();
        if (const char *q = std::strstr(s, ";q=")) e_.query = std::string(q + 3).substr(0, QUERY_MAX);
        set_dim(&e_, DIM_GENRE, g); set_dim(&e_, DIM_STYLE, st); set_dim(&e_, DIM_DECADE, d);
        set_dim(&e_, DIM_REGION, r); set_dim(&e_, DIM_COUNTRY, c);
        e_.gain = gn;
        char gs[32];
        std::snprintf(gs, sizeof gs, "%.3f", gn);
        core_set(&e_, "gain", gs);
        resync_.store(true);
        return true;
    }

    std::atomic<bool> loading_{false};   // set around a state load (wrapped effSetChunk)
    void requestResync() { resync_.store(true); dirty_.store(true); }

private:
    static long long nowMs()
    {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    // A lit button changed. Under lock. SOURCE x3 pick their source on a value above 0.5. MUSIC ONLY and TRANSPORT SYNC are toggles: the MPC
    // sends one tap on a lit button as two events ~130 ms apart (a Live III log: 1 then 0 when switching off, 0 then 1 when on), so the value
    // means nothing; each tap flips the state once and events within TAP_GAP_MS of that are its second event. The worker tells the host the
    // real state again, so a tap the MPC turned "off" lights up again.
    void stickyChanged(int i, float plain)
    {
        if (i >= P_SOURCE_DISCOGS && i < P_MUSIC_BTN) { if (plain > 0.5f) set_source(&e_, i - P_SOURCE_DISCOGS); dirty_.store(true); return; }
        if (i == P_SOURCE_CRATE || i == P_SOURCE_LIBRARY) { if (plain > 0.5f) set_source(&e_, i == P_SOURCE_CRATE ? SRC_CRATE : SRC_LIBRARY); dirty_.store(true); return; }
        if (i == P_SPEED_33 || i == P_SPEED_45)
        {   // a radio pair, like SOURCE: the lit one is the speed
            if (plain > 0.5f) { e_.speed45 = i == P_SPEED_45; rate_.store(rate_of(&e_)); }
            dirty_.store(true);
            return;
        }
        const auto now = std::chrono::steady_clock::now();
        const bool load = loading_.load();   // a loaded state says what the button is: it is not a tap
        if (!load && std::chrono::duration_cast<std::chrono::milliseconds>(now - pressAt_[i]).count() < TAP_GAP_MS) return;
        pressAt_[i] = now;
        if (i == P_MUSIC_BTN) e_.music = load ? plain > 0.5f : !e_.music;
        else   // P_TRANSPORT_SYNC
        {
            if (load && e_.sync == (plain > 0.5f)) return;
            e_.sync = !e_.sync;
            sync_.store(e_.sync);
            e_.transport_playing.store(false);
            e_.transport_edge.store(0);
            if (!e_.sync && e_.hold) { e_.hold = false; core_set(&e_, "hold_start", "0"); }
            LOG("transport sync %s\n", e_.sync ? "on" : "off");
        }
        dirty_.store(true);
    }

    // A momentary button was pressed. Under lock. The old wrapper's setParameter() body, minus its MPC-event workarounds.
    void press(int i)
    {
        Engine *p = &e_;
        if (i >= P_GENRE_PREV && i <= P_COUNTRY_NEXT)   /* arrows wrap: ANY <-> last entry */
        {
            int d = (i - P_GENRE_PREV) / 2, dir = ((i - P_GENRE_PREV) % 2) ? 1 : -1, n = dim_count(p, d);
            set_dim(p, d, (p->dim[d] + dir + n) % n);
        }
        else if (i == P_PAGE_PREV || i == P_PAGE_NEXT)
        {
            int n = page_count(p);
            stepper_set(p, P_PAGE, (p->page + (i == P_PAGE_NEXT ? 1 : -1) + n) % n);
        }
        else if (i == P_SOURCE_PREV || i == P_SOURCE_NEXT)
            stepper_set(p, P_SOURCE, (p->source + (i == P_SOURCE_NEXT ? 1 : -1) + NSOURCES) % NSOURCES);
        else if (i == P_CHANNEL_PREV || i == P_CHANNEL_NEXT)
        {
            int n = stepper_count(p, P_CHANNEL);
            stepper_set(p, P_CHANNEL, (p->chan + (i == P_CHANNEL_NEXT ? 1 : -1) + n) % n);
        }
        else if (i >= P_MIN_LEN_PREV && i <= P_MUSIC_NEXT)   /* arrows wrap */
        {
            int d = (i - P_MIN_LEN_PREV) / 2, dir = ((i - P_MIN_LEN_PREV) % 2) ? 1 : -1, sp = P_MIN_LEN + d, n = stepper_count(p, sp);
            stepper_set(p, sp, (stepper_index(p, sp) + dir + n) % n);
        }
        else if (i == P_KEYS) p->kb = true;
        else if (i == P_PRESET_PREV || i == P_PRESET_NEXT)
        {
            const int n = (int)p->presets.size(), k = preset_index(p);
            if (n) preset_pick(p, i == P_PRESET_NEXT ? k % n + 1 : k > 1 ? k - 1 : n);
            pendingAt_.store(0);
        }
        else if (i == P_PRESET_SAVE)
        {
            p->del_at = 0;
            p->preset_req.v = settings_now(p);
            p->preset_req.name = preset_title(p);
        }
        else if (i == P_PRESET_DEL && preset_index(p))
        {
            if (preset_index(p) > (int)p->own_presets) { p->notice = "FACTORY PRESETS STAY"; p->notice_at = now_ms() + 3000; }
            else if (now_ms() - p->del_at < DEL_MS) { p->preset_del = p->preset_name; p->del_at = 0; }
            else p->del_at = now_ms();
        }
        else if (is_key(i))
        {
            // a repeat of the same key within KEY_REPEAT_MS is one tap delivered twice, not a second letter
            auto now = std::chrono::steady_clock::now();
            long ms = p->last_key == i ? (long)std::chrono::duration_cast<std::chrono::milliseconds>(now - p->last_key_at).count() : 1 << 20;
            if (ms >= KEY_REPEAT_MS) { p->last_key = i; p->last_key_at = now; type_key(p, PARAMS[i].key + 2); }
        }
        else if (i == P_FIND_SEARCH || i == P_SEARCH)
        {
            auto now = std::chrono::steady_clock::now();
            if (now - p->search_at > std::chrono::milliseconds(500)) { p->search_at = now; do_search(p, i == P_FIND_SEARCH); }
        }
        else if (i == P_PLAY_PAUSE && p->hold) { p->hold = false; core_set(p, "hold_start", "0"); }   // manual start while waiting for MPC's Play
        else if (i == P_PLAY_PAUSE)
        {
            if (core_get(p, "stream_url").empty()) { if (!play_record(p, p->now)) play_result(p, 0); }
            else core_set(p, "play_pause_step", "trigger");
        }
        else if (i == P_STOP) core_set(p, "stop_step", "trigger");
        else if (i == P_REWIND_15) core_set(p, "rewind_15_step", "trigger");
        else if (i == P_FORWARD_15) core_set(p, "forward_15_step", "trigger");
        else if (i >= P_WP_0 && i < P_WP_0 + WAVE_TAPS) wavePick(i - P_WP_0);
        else if (i == P_PITCH_RESET) { p->pitch = 0.0f; rate_.store(rate_of(p)); }
        else if (i >= P_PAD_1 && i <= P_PAD_8) { p->pad_sel = i - P_PAD_1; LOG("pad %d tapped\n", p->pad_sel + 1); player_.hit(p->pad_sel); }
        else if (i == P_DIG) digCurrent(true);
        else if (i == P_NUDGE_BAR_BACK || i == P_NUDGE_BEAT_BACK || i == P_NUDGE_BEAT_FWD || i == P_NUDGE_BAR_FWD)
            session_->nudge(p->pad_sel, i == P_NUDGE_BAR_BACK ? -4 : i == P_NUDGE_BEAT_BACK ? -1 : i == P_NUDGE_BEAT_FWD ? 1 : 4);
        else if (i == P_REROLL) session_->reroll(p->pad_sel);
        else if (i == P_SET_HERE && !p->dug_url.empty() && core_get(p, "stream_url") == p->dug_url)
            session_->setStartAt(p->pad_sel, std::atof(core_get(p, "playback_seconds").c_str()));
        else if (i == P_EXPORT && session_->ready()) session_->exportPads(p->exp_mask, p->bits24 ? 24 : 16, "");
        else if (i == P_LEARN) { p->learning = !p->learning; learn_.store(p->learning); }
        dirty_.store(true);
    }

    void store(int i, float plain) { values_[(size_t)i]->store(param(i).toNormalised(plain), std::memory_order_relaxed); }

    // A stepper's new index. A Q-Link or data-wheel tick moves the host's value by 1/128 of the range, which on a short list (PAGE: 0..2)
    // never reaches the next index: a move that small, off the current index, is one step in its direction. Under lock.
    //
    // A list shorter than the host's range (the styles of one genre, the countries of one region, the pages, the channels) is spread over
    // the whole range, so a fader or knob uses all its travel for whatever the list holds now: the host's value is the index scaled by
    // range / (count - 1) (hostOf), and read back the same way here.
    int stepTarget(int i, float plain)
    {
        const int n = stepper_count(&e_, i);
        if (n < 2) return 0;
        plain = getNormalised(i) * (float)(n - 1);   // the host's value (before the SDK rounds it) as a place in the list
        const int cur = stepper_index(&e_, i), v = (int)std::lround(plain);
        const float tick = (float)(n - 1) / 128.0f, d = plain - (float)cur;
        if (v == cur && tick < 0.5f && std::fabs(d) > 1e-3f && std::fabs(d) <= 1.5f * tick) return cur + (d > 0 ? 1 : -1);
        return v;
    }

    // A list index as the host's (integer) value: spread over the host's range (stepTarget).
    float hostOf(int i, int idx)
    {
        const int n = stepper_count(&e_, i), R = stepMax_[i];
        return n > 1 && R > 0 ? std::round((float)idx * (float)R / (float)(n - 1)) : 0.0f;
    }

    // A tap on the waveform: the needle goes to that slice of the record once it rests (the same path as dragging the arm). Under lock.
    static const int WAVE_TAPS = 52;
    void wavePick(int k)
    {
        if (core_get(&e_, "stream_url").empty()) return;
        e_.arm = std::max(0, std::min(255, (k * 256 + 128) / WAVE_TAPS));
        armDrag_ = true;
        armAt_ = nowMs();
    }

    // The tonearm moved: our own value coming back from the host, or the user dragging it (on the screen or a Q-Link). A drag holds the
    // arm where it was let go and seeks there once it rests (animate). Under lock.
    void armMoved(int v)
    {
        for (int k : armSent_) if (k == v) return;   // an echo of a value the worker sent
        if (v == e_.arm && !armDrag_) return;
        if (core_get(&e_, "stream_url").empty()) return;   // nothing on the deck: the worker puts the arm back on its rest
        e_.arm = std::max(0, std::min(255, v));
        armDrag_ = true;
        armAt_ = nowMs();
    }

    // the star as asked for: at once, not when the file is written. Under lock.
    bool starred()
    {
        const std::string url = star_target(&e_).r.url;
        for (size_t i = e_.star_req.size(); i-- > 0;) if (e_.star_req[i].first.r.url == url) return e_.star_req[i].second;
        return crate_find(&e_, url) >= 0;
    }

    // The value the host should show for a parameter, from the plugin's own state. Under lock.
    float want(int i)
    {
        switch (PARAMS[i].type)
        {
        case T_STEPPER: return hostOf(i, stepper_index(&e_, i));
        case T_OPTION: return e_.kb ? 1.0f : 0.0f;
        case T_FLOAT: return i == P_PITCH ? e_.pitch : e_.gain;
        case T_TOGGLE:
            if (i == P_SKIN) return (float)e_.skin;
            if (i == P_AUTO_DIG) return e_.auto_dig ? 1.0f : 0.0f;
            if (i == P_EXP_PAD) return (e_.exp_mask >> e_.pad_sel) & 1 ? 1.0f : 0.0f;
            if (i == P_BITS24) return e_.bits24 ? 1.0f : 0.0f;
            if (i == P_TEMPO_LOCK) return e_.tempo_lock ? 1.0f : 0.0f;
            if (i == P_CHOKE) return e_.choke ? 1.0f : 0.0f;
            if (i == P_STAR) return starred() ? 1.0f : 0.0f;
            if (i >= P_EXP_1 && i <= P_EXP_8) return (e_.exp_mask >> (i - P_EXP_1)) & 1 ? 1.0f : 0.0f;
            return e_.x2 ? 1.0f : 0.0f;
        case T_ANIM:
            if (i >= P_WF_0 && i < P_WF_0 + cd::ENV_COLS) return (float)e_.wave[i - P_WF_0];
            if (i >= P_ART_0) return (float)e_.art[i - P_ART_0];
            return i == P_PLATTER ? std::floor(e_.platter) : i == P_ARM ? (float)e_.arm : (float)e_.tint;
        case T_SLOT: return current_result(&e_) == e_.page * SLOTS + (i - P_RESULT_1) ? 1.0f : 0.0f;
        case T_TRIGGER: return is_sticky(i) && sticky_on(&e_, i) ? 1.0f : 0.0f;
        case T_LEVEL:
            if (i == P_PLAY_STATE) return playState();
            return lamps(i == P_LEVEL_L ? peakL_.load() : peakR_.load());
        default: return 0.0f;
        }
    }

    // for the PLAY and STOP lamps: 0 stopped, 1 streaming, 2 paused, 3 buffering or waiting for MPC's Play. Under lock.
    float playState()
    {
        if (!e_.core) return 0.0f;
        const std::string st = core_get(&e_, "stream_status");
        if (e_.hold && !core_get(&e_, "stream_url").empty()) return 3.0f;
        if (st == "streaming") return 1.0f;
        if (st == "paused") return 2.0f;
        if (st == "buffering" || st == "loading") return 3.0f;
        return 0.0f;
    }

    // peak -> lit lamps 0..10 on a dB ladder (-48 .. 0)
    static float lamps(float peak)
    {
        static const float th[10] = {-48, -36, -24, -18, -12, -9, -6, -3, -1, 0};
        const float db = 20.0f * std::log10(std::max(peak, 1e-6f));
        int n = 0;
        for (float t : th) if (db >= t - 0.01f) ++n;
        return (float)n;
    }

    // One worker pass (every ~50 ms): release buttons, keep the host in step with the state, ask it to re-read changed text.
    // The deck skin's moving parts: the record turns while it plays (33 1/3 rpm = 200 degrees a second, times the rate), the tonearm
    // follows the track (frame 0 at the lead-in, 31 at the end). And the global skin switch, shared through a file. Worker thread.
    // The SAMPLE tab's waveform: the record's loudness in ENV_COLS columns, each tagged with the zone it is in (0 outside the pads,
    // 1 inside a pad, 2 inside the selected pad). Under lock.
    void waveCells()
    {
        unsigned char w[cd::ENV_COLS];
        std::memset(w, 0, sizeof w);
        if (session_ && session_->ready())
        {
            const std::vector<float> env = session_->envelope();
            const std::vector<cd::Pad> pads = session_->pads();
            const double dur = session_->duration();
            if ((int)env.size() == cd::ENV_COLS && dur > 0)
                for (int c = 0; c < cd::ENV_COLS; ++c)
                {
                    const double t = (c + 0.5) * dur / cd::ENV_COLS;
                    int zone = 0;
                    for (size_t k = 0; k < pads.size(); ++k)
                        if (t >= pads[k].start && t < pads[k].end) zone = std::max(zone, (int)k == e_.pad_sel ? 2 : 1);
                    w[c] = (unsigned char)(zone * 16 + std::min(15, (int)std::lround(env[(size_t)c] * 15.0f)));
                }
        }
        std::memcpy(e_.wave, w, sizeof w);
    }

    void animate()
    {
        const long long now = nowMs();
        const float dt = lastAnim_ ? (float)(now - lastAnim_) * 0.001f : 0.0f;
        lastAnim_ = now;
        {
            std::lock_guard<std::mutex> lk(e_.lock);
            waveCells();
            if (e_.core)
            {
                // the record turns on the 64-bit MPCs only: the redraw costs a Gen1 (armv7) more than it is worth
                const bool spinning = SPIN_RECORD && !e_.hold && core_get(&e_, "stream_status") == "streaming";
                if (spinning) e_.platter = std::fmod(e_.platter + 200.0f * rate_of(&e_) * std::min(dt, 0.25f), 360.0f);
                const bool deck = on_deck(&e_);
                int dur = deck ? clock_seconds(e_.now.duration) : 0;
                if (deck && dur <= 0 && session_->ready() && session_->recipe().url == e_.now.r.url) dur = (int)session_->duration();   // starred from a reopened project: no length with it
                const int at = clock_seconds(core_get(&e_, "playback_time"));
                const bool loaded = dur > 0;
                if (armDrag_ && loaded && now - armAt_ >= ARM_REST_MS)
                {   // the arm was let go: drop the needle there, and keep it there until the track's clock catches up
                    armDrag_ = false;
                    seekTo_ = e_.arm * dur / 256;
                    seekUntil_ = now + 4000;
                    core_set(&e_, "seek_to_seconds", std::to_string(seekTo_).c_str());
                    LOG("needle drop at %d / %d s\n", seekTo_, dur);
                }
                if (!loaded) { armDrag_ = false; seekUntil_ = 0; e_.arm = 0; }
                else if (!armDrag_ && (now >= seekUntil_ || std::abs(at - seekTo_) <= 1)) { seekUntil_ = 0; e_.arm = std::min(255, at * 256 / dur); }
                // a new record on the deck: its cover colours the label (on a thread of its own: seconds of network)
                const std::string cover = deck ? cover_url(e_.now) : std::string();
                if (cover != coverFor_ && !coverBusy_.load())
                {
                    coverFor_ = cover;
                    if (cover.empty()) { e_.tint = 0; art_blank(e_.art); }
                    else
                    {
                        if (coverThread_.joinable()) coverThread_.join();
                        coverBusy_.store(true);
                        coverThread_ = std::thread([this, cover] {
                            unsigned short cells[ART_CELLS];
                            art_blank(cells);
                            const int t = fetch_cover(engineDir_, cover, cells);
                            {
                                std::lock_guard<std::mutex> g(e_.lock);
                                if (coverFor_ == cover)
                                {
                                    e_.tint = t >= 0 ? t : 0;
                                    std::memcpy(e_.art, cells, sizeof cells);
                                }
                            }
                            LOG("cover %s -> tint %d\n", cover.c_str(), t);
                            coverBusy_.store(false);
                        });
                    }
                }
            }
        }
        int skin;
        {
            std::lock_guard<std::mutex> lk(e_.lock);
            skin = e_.skin;
        }
        if (skinDirty_.exchange(false)) writeSkin(skin);
        else if (++tick_ % 20 == 0)   // another instance switched it (about once a second)
        {
            const int s = readSkin();
            std::lock_guard<std::mutex> lk(e_.lock);
            e_.skin = s;
        }
    }

    // ---- skin switch (global): "sampler" or "deck" in <plugin folder>/cratedigger-skin.txt; the deck when nothing was picked ------
    int readSkin() const
    {
        std::ifstream f(skinFile_);
        std::string w;
        return (f >> w && w == "sampler") ? 0 : 1;
    }

    void writeSkin(int v) const   // worker thread (.tmp + rename)
    {
        const std::string tmp = skinFile_ + ".tmp";
        { std::ofstream f(tmp, std::ios::trunc); if (!f) return; f << (v ? "deck" : "sampler") << "\n"; }
        std::rename(tmp.c_str(), skinFile_.c_str());
    }

    // CHOP (or a new record with AUTO on): fetch, analyse and cut the playing record into pads. Under lock.
    void digCurrent(bool manual)
    {
        const std::string url = core_get(&e_, "stream_url");
        if (!session_) return;
        if (manual && url.empty() && session_->state() == cd::SampleSession::FAILED)
        {   // nothing on the deck and the last record did not come (a project opened offline): CHOP tries it again
            const cd::Recipe r = session_->recipe();
            if (!r.empty()) session_->restore(r);
            return;
        }
        if (url.empty() || e_.now.r.empty()) return;
        if (!manual && (url == e_.dug_url || (url == e_.no_auto && !e_.crate_play))) return;
        e_.no_auto.clear();
        e_.dug_url = url;
        const int in = crate_find(&e_, e_.now.r.url);
        if (!manual && in >= 0 && e_.crate[(size_t)in].r.cuts.size() == (size_t)cd::NPADS)
        {   // a starred record brings its own pads (CHOP picks new ones)
            LOG("dig %s (crate)\n", e_.now.r.url.c_str());
            session_->restore(e_.crate[(size_t)in].r);
            return;
        }
        const std::string title = full_title(e_.now);
        const std::string note = title + (e_.now.year.empty() ? "" : " (" + e_.now.year + ")") + "\n" + e_.now.r.url;
        LOG("dig %s (%s)\n", e_.now.r.url.c_str(), manual ? "CHOP" : "auto");
        session_->dig(e_.now.r.url, title, note);
    }

    // With AUTO CHOP on, the record after this one is fetched and analysed while this one plays. Under lock.
    void prepareNext()
    {
        if (!session_ || !e_.core) return;
        if (!e_.auto_dig) { e_.next_url.clear(); session_->prepare(""); return; }
        if (!on_deck(&e_) || !session_->ready() || session_->recipe().url != e_.now.r.url) return;   // this one first
        const int i = current_result(&e_);
        if (i < 0) return;                       // other rows on show now: what was asked for stands
        const std::string next = i + 1 < result_count(&e_) ? result_at(&e_, i + 1).r.url : std::string();
        if (next != e_.next_url) LOG("next: %s\n", next.c_str());
        e_.next_url = next;
        session_->prepare(next);
    }
    unsigned prepTick_ = 0;

    // the SAMPLE tab's settings to the pad player, and a learned note back to the state. Worker thread.
    void syncPads()
    {
        std::lock_guard<std::mutex> lk(e_.lock);
        const int hp = hitPad_.exchange(-1);
        if (hp >= 0) e_.pad_sel = hp;
        const int l = learned_.exchange(-1);
        if (l >= 0) { cd::set_pad_note(e_.pad_notes, e_.pad_sel, l); e_.learning = false; dirty_.store(true); LOG("pad %d is note %d\n", e_.pad_sel + 1, l); }
        if (!learn_.load()) e_.learning = false;
        for (int k = 0; k < cd::NPADS; ++k) player_.setMode(k, e_.pad_modes[k]);
        player_.quantize.store(e_.quantize);
        player_.lock.store(e_.tempo_lock);
        player_.choke.store(e_.choke);
        for (int k = 0; k < cd::NPADS; ++k) padNote_[k].store(e_.pad_notes[k]);
        {   // a line in the log when the pads did something, to see what the host sent and what the player did
            const unsigned h = player_.nHits.load(), on = player_.nOn.load(), off = player_.nOff.load(), ad = player_.nAdopt.load();
            if (h != lh_ || on != lon_ || off != loff_ || ad != lad_)
            {
                lh_ = h; lon_ = on; loff_ = off; lad_ = ad;
                LOG("pads: screen hits %u, midi on %u off %u, new cuts %u, sounding %02x, sel %d, modes %d%d%d%d%d%d%d%d\n", h, on, off, ad, player_.playingMask(),
                    e_.pad_sel + 1, e_.pad_modes[0], e_.pad_modes[1], e_.pad_modes[2], e_.pad_modes[3], e_.pad_modes[4], e_.pad_modes[5], e_.pad_modes[6], e_.pad_modes[7]);
            }
        }
        if (!e_.recall.empty() && session_ && e_.core)
        {
            LOG("recall %s (%d pads)\n", e_.recall.url.c_str(), (int)e_.recall.cuts.size());
            e_.dug_url = e_.recall.url;
            e_.no_auto = core_get(&e_, "stream_url");
            follow_.opened(e_.recall);   // a project's pads are not an edit: the crate keeps its own
            session_->restore(e_.recall);
            e_.recall = cd::Recipe();
        }
        if (e_.auto_dig || e_.crate_play) digCurrent(false);
        if (++prepTick_ % 10 == 0) prepareNext();
        e_.crate_play = false;
    }
    unsigned lh_ = 0, lon_ = 0, loff_ = 0, lad_ = 0;

    // MY CRATE and the presets: their files are read and written here, on a thread of its own (a drive can take longer than the worker,
    // which feeds the audio, may wait). The rest of the plugin sees copies.
    void libraryMain(std::string dir)
    {
        cd::Crate crate;
        cd::PresetBook book;
        crate.setPath(dir + "/crate.txt");
        book.setPath(dir + "/presets.txt");
        cd::Library lib;
        lib.setPath(dir + "/library.idx");
        uint32_t seed = (uint32_t)std::chrono::system_clock::now().time_since_epoch().count();
        std::vector<std::string> scanned;      // the drives of the last scan
        bool ever = false, loaded = false;
        for (unsigned tick = 0; !quit_.load(); ++tick)
        {
            libraryPass(lib, dir, seed, scanned, ever, loaded, tick);
            std::vector<std::pair<cd::Record, bool>> stars;
            cd::Preset save;
            std::string del, why, saved, cutsUrl;
            std::vector<cd::Recipe::Cut> cuts;
            {
                std::lock_guard<std::mutex> lk(e_.lock);
                stars = e_.star_req;
                std::swap(save, e_.preset_req);
                std::swap(del, e_.preset_del);
                if (tick % 5 == 0 && session_->ready())
                {   // the pads of a starred record moved: the crate follows
                    const cd::Recipe r = session_->recipe();
                    const int i = r.cuts.size() == (size_t)cd::NPADS ? crate_find(&e_, r.url) : -1;
                    if (i >= 0 && follow_.moved(r, e_.crate[(size_t)i].r)) { cutsUrl = r.url; cuts = r.cuts; }
                }
            }
            bool c = false, b = false;
            for (const auto &q : stars)
            {
                const bool ok = q.second ? crate.add(q.first) || crate.find(q.first.r.url) >= 0 : crate.remove(q.first.r.url) || crate.find(q.first.r.url) < 0;
                if (!ok) why = crate.records().size() >= (size_t)cd::Crate::MAX ? "THE CRATE IS FULL" : "CANNOT WRITE THE CRATE";
                LOG("crate %s %s%s\n", q.second ? "+" : "-", q.first.r.url.c_str(), ok ? "" : " failed");
                c = true;
            }
            if (!cutsUrl.empty()) { const bool ok = crate.setCuts(cutsUrl, cuts); LOG("crate pads %s%s\n", cutsUrl.c_str(), ok ? "" : " failed"); c = true; }
            if (!save.v.empty())
            {
                book.refresh();
                int i = book.same(save.v);
                if (i < 0) i = book.add(save, cd::factory_presets());
                if (i >= 0) saved = book.presets()[(size_t)i].name;
                else why = book.presets().size() >= (size_t)cd::PresetBook::MAX ? "NO ROOM FOR MORE PRESETS" : "CANNOT WRITE THE PRESETS";
                b = true;
            }
            if (!del.empty()) { if (!book.remove(del)) why = "CANNOT WRITE THE PRESETS"; b = true; }
            if (tick % 10 == 0) { c = crate.refresh() || c; b = book.refresh() || b; }
            if (c || b || !why.empty())
            {
                std::lock_guard<std::mutex> lk(e_.lock);
                if (c)
                {
                    e_.crate = crate.records();
                    e_.star_req.erase(e_.star_req.begin(), e_.star_req.begin() + (long)stars.size());
                    crate_list(&e_);
                }
                if (b)
                {
                    e_.presets = book.presets();
                    e_.own_presets = e_.presets.size();
                    const auto &f = cd::factory_presets();
                    e_.presets.insert(e_.presets.end(), f.begin(), f.end());
                }
                if (!saved.empty()) e_.preset_name = saved;
                if (!why.empty()) { e_.notice = why; e_.notice_at = now_ms() + 4000; }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
    // LIBRARY: answers a search, and scans when the source is first picked and when a drive comes or goes (library thread)
    void libraryPass(cd::Library &lib, const std::string &dir, uint32_t &seed, std::vector<std::string> &scanned, bool &ever, bool &loaded, unsigned tick)
    {
        bool on, ask, looking;
        cd::LibraryQuery q;
        {
            std::lock_guard<std::mutex> lk(e_.lock);
            on = e_.lib_on; ask = e_.lib_ask; q = e_.lib_query; looking = e_.source == SRC_LIBRARY;
            e_.lib_ask = false;
        }
        if (!on) return;
        const bool ended = scanEnded_.exchange(false);
        if (!loaded || ended) { lib.refresh(); loaded = true; }
        if (ended) ask = ask || [&] { std::lock_guard<std::mutex> lk(e_.lock); return e_.view == VIEW_LIBRARY && e_.list.empty(); }();
        if (!scanning_.load() && (!ever || (looking && tick % 20 == 0)))
        {
            const std::vector<std::string> roots = cd::music_roots(dir);
            std::string engine, txt;               // library.txt, next to channels.txt: which folders (cd_library.py reads it)
            { std::lock_guard<std::mutex> lk(e_.lock); engine = engineDir_; txt = e_.channels_path.substr(0, e_.channels_path.rfind('/') + 1) + "library.txt"; }
            std::vector<std::string> what = roots;  // a change of drives, or of the list, is a new scan
            struct stat sb;
            what.push_back(stat(txt.c_str(), &sb) == 0 ? std::to_string((long long)sb.st_mtime) + " " + std::to_string((long long)sb.st_size) : "");
            if (!ever || what != scanned)
            {
                if (!engine.empty())
                {
                    ever = true;
                    scanned = what;
                    if (scan_.joinable()) scan_.join();
                    scanning_.store(true);
                    { std::lock_guard<std::mutex> lk(e_.lock); e_.lib_scan = 0; }
                    std::vector<std::string> args{engine + "/bin/python3/bin/python3.11", "-I", mpc::contentPath("engine") + "/bin/cd_library.py", "--list", txt, dir + "/library.idx"};
                    args.insert(args.end(), roots.begin(), roots.end());
                    scan_ = std::thread([this, args] {
                        const int rc = cd::run_lines(args, [this](const std::vector<std::string> &f) {
                            if (f[0] == "PROGRESS" && f.size() > 1) { std::lock_guard<std::mutex> lk(e_.lock); e_.lib_scan = std::atoi(f[1].c_str()); }
                            else { std::string t; for (const auto &x : f) t += x + " "; LOG("library: %s\n", t.c_str()); }
                        }, quit_);
                        if (rc != 0) LOG("library: the scan ended with %d\n", rc);
                        { std::lock_guard<std::mutex> lk(e_.lock); e_.lib_scan = -1; }
                        scanEnded_.store(true);
                        scanning_.store(false);
                    });
                }
            }
        }
        size_t total = 0;
        std::vector<cd::Record> found;
        if (ask) found = lib.search(q, ++seed, total);
        std::lock_guard<std::mutex> lk(e_.lock);
        e_.lib_size = lib.size();
        if (ask && e_.view == VIEW_LIBRARY && !e_.lib_ask)
        {
            e_.list = found;
            e_.lib_total = total;
            e_.lib_wait = false;
            e_.page = 0;
        }
    }
    std::thread library_, scan_;
    std::atomic<bool> scanning_{false}, scanEnded_{false};
    cd::CrateFollow follow_;

    void uiPass(bool force)
    {
        animate();
        syncPads();
        const long long pg = pendingAt_.load();
        if (pg && (force || nowMs() - pg >= 40))
        {
            pendingAt_.store(0);
            std::lock_guard<std::mutex> lk(e_.lock);
            if (pendingGenre_ != e_.dim[DIM_GENRE]) { stepper_set(&e_, P_GENRE, pendingGenre_); }
        }
        if (int edge = e_.transport_edge.exchange(0))
        {
            std::lock_guard<std::mutex> lk(e_.lock);
            if (e_.sync) transport_edge_locked(&e_, edge > 0);
        }
        for (int i = 0; i < NPARAMS; ++i)
            if (release_[i].load()) { release_[i].store(false); held_[i].store(false); last_[i] = 0.0f; store(i, 0.0f); notifyHostParameterChanged(i); }
        if (resync_.exchange(false)) { std::fill(shown_.begin(), shown_.end(), std::string("\x01")); }
        bool textChanged = false;
        std::vector<int> push;
        {
            std::lock_guard<std::mutex> lk(e_.lock);
            load_channels(&e_);
            for (int i = 0; i < NPARAMS; ++i)
            {
                if (PARAMS[i].type == T_TRIGGER && !is_sticky(i)) continue;
                // the host's stored value follows the plugin's state (a lit button the host just switched off lights again)
                if (PARAMS[i].type != T_READOUT && !(i == P_GENRE && pendingAt_.load()) && !(i == P_ARM && armDrag_)
                    && std::fabs(want(i) - get(i)) > 1e-4f) push.push_back(i);
                if (PARAMS[i].type != T_TRIGGER)
                {
                    std::string t = display(&e_, i);
                    if (t != shown_[(size_t)i])
                    {
                        shown_[(size_t)i] = t;
                        textChanged = true;
                        if (PARAMS[i].type == T_READOUT) push.push_back(i);   // the counter moves so the host sees an event
                    }
                }
            }
        }
        for (int i : push)
        {
            float v;
            if (PARAMS[i].type == T_READOUT) { counter_[i] = (counter_[i] + 1) & 255; v = (float)counter_[i]; }
            else { std::lock_guard<std::mutex> lk(e_.lock); v = want(i); }
            if (i == P_ARM) { std::lock_guard<std::mutex> lk(e_.lock); armSent_[armSentN_++ % 4] = (int)v; }
            // a result row that went dark (or lit) on our side: the next tap is a change from this value, not from the last tap's
            if (PARAMS[i].type == T_SLOT) { std::lock_guard<std::mutex> lk(e_.lock); last_[i] = v; }
            store(i, v);
            notifyHostParameterChanged(i);
        }
        if (textChanged) requestDisplayUpdate();
    }

    void workerMain()
    {
        if (!e_.api) { std::lock_guard<std::mutex> lk(e_.lock); e_.engine_error = "ENGINE API MISSING"; }
        else
        {
            std::string err;
            bool legacy = false;
            const std::string dir = locate_engine(err, legacy);
#ifdef CD_TEST
            const std::string docs = "build/test/docs";
#else
            const std::string docs = cd::documents_folder(mpc::pluginFolder());
#endif
            library_ = std::thread(&CrateDigger::libraryMain, this, docs + "/CrateDigger");
            std::lock_guard<std::mutex> lk(e_.lock);
            if (dir.empty()) e_.engine_error = err;
            else
            {
                engineDir_ = dir;
                e_.channels_path = (legacy ? dir : mpc::pluginFolder()) + "/channels.txt";
                yt_set_token_file(((legacy ? dir : mpc::pluginFolder()) + "/discogs_token.txt").c_str());
                e_.core = e_.api->create_instance(dir.c_str(), nullptr);
                if (!e_.core) e_.engine_error = "ENGINE FAILED TO START";
                else { core_set(&e_, "search_provider", "cratedig"); core_set(&e_, "gain", "1.000"); }
                // the SAMPLE tab: records cached and pads exported in the MPC's documents folder (else the plugin folder)
                session_->setIO(cd::spawn_io(dir, docs + "/CrateDigger/.cache", 12, mpc::contentPath("engine") + "/bin/cd_fetch.py"));
                session_->setExportRoot(docs);
                LOG("sample: documents %s\n", docs.c_str());
            }
            LOG("engine '%s' core=%p %s\n", dir.c_str(), e_.core, e_.engine_error.c_str());
        }
        int16_t block[BLOCK * 2];
        auto nextUi = std::chrono::steady_clock::now();
        while (!quit_.load())
        {
            auto now = std::chrono::steady_clock::now();
            if (now >= nextUi) { nextUi = now + std::chrono::milliseconds(50); uiPass(false); }
            uint32_t fill = e_.wpos.load() - e_.rpos.load();
            if (!e_.core || fill + BLOCK > (uint32_t)TARGET_FILL) { std::this_thread::sleep_for(std::chrono::milliseconds(2)); continue; }
            { std::lock_guard<std::mutex> lk(e_.lock); e_.api->render_block(e_.core, block, BLOCK); }
            uint32_t w = e_.wpos.load();
            for (int i = 0; i < BLOCK; ++i)
            {
                uint32_t k = (w + (uint32_t)i) & (RING - 1);
                e_.ring[k * 2] = block[i * 2];
                e_.ring[k * 2 + 1] = block[i * 2 + 1];
            }
            e_.wpos.store(w + BLOCK);
        }
    }

public:
    // ---- the MPC's PRESET menu (UI thread) ---------------------------------------------------------------------------------------------
    int menuCurrent() { std::lock_guard<std::mutex> lk(e_.lock); return preset_index(&e_); }
    std::string menuName(int i)
    {
        std::lock_guard<std::mutex> lk(e_.lock);
        if (i == 0) { LOG("the PRESET menu was listed\n"); return "Default"; }
        return i <= (int)e_.presets.size() ? e_.presets[(size_t)i - 1].name : std::string("-");
    }
    void menuPick(int i)
    {
        std::lock_guard<std::mutex> lk(e_.lock);
        // opening a project, the host may also name the preset it was saved with: the project's own settings have the last word
        if (loading_.load() || now_ms() - loadedAt_.load() < 3000) { LOG("PRESET menu: %d while a project opens, left alone\n", i); return; }
        if (i < 1 || i > (int)e_.presets.size()) return;      // Default, or an empty slot
        pendingAt_.store(0);
        preset_pick(&e_, i);
        dirty_.store(true);
    }
    std::atomic<long long> loadedAt_{-100000};
#ifdef CD_TEST
    Engine &engine() { return e_; }
    void passNow() { uiPass(true); }
    std::string textOf(int i) { std::lock_guard<std::mutex> lk(e_.lock); return display(&e_, i); }
    float valueOf(int i) { return get(i); }
#endif
private:
    Engine e_;
    cd::PadBank bank_;                                  // before the session and the player, which use it
    cd::PadPlayer player_{bank_};
    std::unique_ptr<cd::SampleSession> session_;
    std::atomic<bool> learn_{false};                    // LEARN armed: process() takes the next note as the selected pad's
    std::atomic<int> learned_{-1}, hitPad_{-1};
    std::atomic<int> padNote_[cd::NPADS] = {{36}, {37}, {38}, {39}, {40}, {41}, {42}, {43}};
    std::atomic<float> gainNow_{1.0f};
    std::thread worker_;
    std::atomic<bool> quit_{false}, resync_{false}, dirty_{false}, sync_{false};
    std::atomic<long long> pendingAt_{0};
    std::atomic<float> peakL_{0.0f}, peakR_{0.0f};
    std::atomic<float> rate_{1.0f};      // the deck's playback rate (rate_of), read by process()
    double frac_ = 0.0;                  // process() only: where between two ring frames the varispeed read is
    std::string skinFile_;
    std::atomic<bool> skinDirty_{false};
    long long lastAnim_ = 0;
    std::string engineDir_, coverFor_;   // the engine bundle (for ffmpeg); the cover the label colour was taken from
    std::thread coverThread_;
    std::atomic<bool> coverBusy_{false};
    unsigned tick_ = 0;
    int pendingGenre_ = 0;
    int stepMax_[NPARAMS] = {0};         // each stepper's top index as the host knows it (stepTarget)
    bool armDrag_ = false;               // the tonearm is being dragged (armMoved): the worker leaves it where the user put it
    long long armAt_ = 0, seekUntil_ = 0;
    int seekTo_ = 0;
    int armSent_[4] = {-1, -1, -1, -1};  // the arm values the worker last told the host (their echoes are not drags)
    unsigned armSentN_ = 0;
    std::atomic<bool> *held_ = nullptr, *release_ = nullptr;
    float *last_ = nullptr;
    std::vector<std::string> shown_;
    int counter_[NPARAMS] = {0};
    std::chrono::steady_clock::time_point pressAt_[NPARAMS];   // when each toggle last flipped
};

// The same entry as MPC_PLUGIN_ENTRY, plus two wrapped dispatcher ops: effSetChunk reads a 1.x wrapper project, and effGetParamDisplay lets the
// text parameters (status, now playing, result rows) be longer than the SDK's 31 characters (the MPC reads up to 100).
namespace {
VstIntPtr (*g_origDispatcher)(AEffect *, VstInt32, VstInt32, VstIntPtr, void *, float) = nullptr;

VstIntPtr cdDispatcher(AEffect *e, VstInt32 opcode, VstInt32 index, VstIntPtr value, void *ptr, float opt)
{
    if (opcode == effSetChunk && e->object && ptr)
    {
        CrateDigger *p = static_cast<CrateDigger *>(e->object);
        if (value >= 4 && std::memcmp(ptr, "MPCP", 4) == 0)
        {
            p->loading_.store(true);
            const VstIntPtr r = g_origDispatcher(e, opcode, index, value, ptr, opt);
            p->loading_.store(false);
            p->loadedAt_.store(now_ms());
            p->requestResync();
            return r;
        }
        return p->loadLegacy(static_cast<const char *>(ptr), (size_t)value) ? 1 : 0;
    }
    if (e->object)
    {
        CrateDigger *p = static_cast<CrateDigger *>(e->object);
        auto name = [&](int i) { const std::string s = p->menuName(i); std::strncpy(static_cast<char *>(ptr), s.c_str(), kVstMaxProgNameLen); static_cast<char *>(ptr)[kVstMaxProgNameLen] = 0; };
        if (opcode == effSetProgram) { p->menuPick((int)value); return 0; }
        if (opcode == effGetProgram) return p->menuCurrent();
        if (opcode == effGetProgramName && ptr) { const int i = p->menuCurrent(); if (i) name(i); else std::strcpy(static_cast<char *>(ptr), "Default"); return 0; }
        if (opcode == effGetProgramNameIndexed) { if (!ptr || index < 0 || index > MENU_SLOTS) return 0; name(index); return 1; }
    }
    if (opcode == effGetParamDisplay && e->object && ptr && index >= 0 && index < NPARAMS && PARAMS[index].type != T_TRIGGER)
    {
        std::string s = static_cast<CrateDigger *>(e->object)->displayText(index);
        std::strncpy(static_cast<char *>(ptr), s.c_str(), 99);
        static_cast<char *>(ptr)[99] = 0;
        return 0;
    }
    return g_origDispatcher(e, opcode, index, value, ptr, opt);
}
} // namespace

extern "C" MPC_EXPORT AEffect *VSTPluginMain(audioMasterCallback host)
{
    if (host != nullptr && host(nullptr, audioMasterVersion, 0, 0, nullptr, 0.0f) == 0) return nullptr;   // host is VST1 only
    if (!g_log) g_log = std::fopen("/tmp/cratedigger_vst.log", "a");
    // A write to a dead child's pipe must not kill the MPC. Only touch SIGPIPE if the host left it at the default.
    struct sigaction sa;
    if (sigaction(SIGPIPE, nullptr, &sa) == 0 && sa.sa_handler == SIG_DFL) signal(SIGPIPE, SIG_IGN);
    AEffect *e = mpc::detail::createEffect(new CrateDigger(), host);
    if (e && !g_origDispatcher) g_origDispatcher = e->dispatcher;
    if (e) e->dispatcher = cdDispatcher;
    return e;
}
