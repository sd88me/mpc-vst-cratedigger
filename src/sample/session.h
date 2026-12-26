// Crate Digger SAMPLE tab: one record from "dig it" to eight playable, exportable pads. Runs on its own thread; the plugin's audio
// thread takes the pads' audio through PadBank (lock free). Tested offline by tests/session_test.cpp with a fake fetcher/decoder.
//
//   dig(url)  fetch the whole record into the cache (cd_fetch.py), decode it (mono 11 kHz) and analyse it, pick the pads, then cut
//             each pad from the cache at 44.1 kHz stereo (onset-snapped edges, the wild card reversed or slowed) and publish it.
//   edits     re-roll, bar length, nudge by a beat or a bar, set the start at a time: the pad is cut again and republished.
//   export    the ticked pads as WAVs with tempo / key / loop, a drum program (.xpm) and a source note, in one folder.
#pragma once
#include "analysis.h"
#include "export.h"

#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace cd {

static const int NPADS = 8;
static const int PAD_SR = 44100;

// one pad's audio, stereo interleaved float at PAD_SR, as it will be exported
struct PadBuffer
{
    std::vector<float> lr;
    double bpm = 0;          // its own tempo (bars * 4 beats over its length); 0 for a one-shot
    size_t frames() const { return lr.size() / 2; }
};

// Hands buffers from the session thread to the audio thread without locks: the session publishes into `pending`, the audio thread
// adopts it at the start of a block and hands the old one back through `retired`, which the session frees.
struct PadBank
{
    std::atomic<PadBuffer *> pending[NPADS];
    std::atomic<PadBuffer *> retired[NPADS];
    PadBuffer *current[NPADS];   // audio thread only
    PadBank();
    ~PadBank();
    void publish(int pad, PadBuffer *b);   // session thread; frees what the audio thread has retired
    void collect();                         // session thread: free retired buffers
    bool adopt(int pad);                    // audio thread: true when pad's buffer changed (its voice must stop)
};

struct SessionIO
{
    // fetch url into the cache; returns the local file, or "" with err. progress(0..100) may be called. cancel: stop soon.
    std::function<std::string(const std::string &url, std::string &title, std::string &err, const std::function<void(int)> &progress,
                              const std::atomic<bool> &cancel)> fetch;
    // decode [start, start+len) seconds of file (len <= 0: to the end) to interleaved float at sr with ch channels
    std::function<bool(const std::string &file, double start, double len, int sr, int ch, std::vector<float> &out, std::string &err)> decode;
};

// a file as a link the engine and a recipe can hold, and back ("" when it is not one)
std::string file_url(const std::string &path);
std::string url_path(const std::string &url);

// What brings a record's pads back: where it came from and where each pad sits in it (no audio). Saved with a project, kept in the crate.
struct Recipe
{
    struct Cut { double start = 0; int beats = 16, mod = MOD_NONE, role = ROLE_LOOP; };
    std::string url, title, note;
    std::vector<Cut> cuts;                 // NPADS of them, or none: pick the pads again
    bool empty() const { return url.empty(); }
    std::string text() const;              // lines: a version, url, title, note, then a line per pad
    static bool parse(const std::string &s, Recipe &r);
};

struct ExportResult
{
    bool ok = false;
    std::string folder, error;
    int written = 0;
};

class SampleSession
{
public:
    enum State { IDLE, FETCHING, ANALYSING, CUTTING, READY, EXPORTING, FAILED };

    explicit SampleSession(PadBank &bank);
    ~SampleSession();
    void setIO(const SessionIO &io);
    void setExportRoot(const std::string &dir);   // the folder CrateDigger/ goes in (the MPC's documents folder)

    // a new record (url, or a local file path starting with '/'); the source note says where it came from
    void dig(const std::string &url, const std::string &title, const std::string &source_note);
    void restore(const Recipe &r);                 // the same as dig, but the pads go where the recipe says
    Recipe recipe() const;                         // the record and its pads now; what was asked for while it is fetched, or if that failed
    // the record that will probably be dug next ("" for none): fetched and analysed ahead on a thread of its own, at low priority, while no dig
    // runs, so that its dig only has to cut. Say it as often as you like. One record is kept ready.
    void prepare(const std::string &url);
    bool prepared(const std::string &url) const;
    void cancel();

    State state() const { return (State)state_.load(); }
    int progress() const { return progress_.load(); }
    std::string status() const;                    // one line for the screen
    bool ready() const { return state_.load() == READY || state_.load() == EXPORTING; }

    // a copy of what the pads are now (start, end, role, key, mod), for the screen
    std::vector<Pad> pads() const;
    Analysis analysis() const;
    std::vector<float> envelope() const;   // the waveform columns (ENV_COLS, 0..1), empty before a dig
    double duration() const;

    // edits (queued; each cuts and republishes its pad)
    void setOptions(const PadOptions &o);         // the next dig's bar lengths and seed
    void reroll(int pad);
    void setLength(int pad, int beats);           // 2 (half a bar) .. 64 beats
    int lengthBeats(int pad) const;               // the pad's length now, in beats
    void nudge(int pad, int beats);                // +-1 beat, +-4 a bar
    void setStartAt(int pad, double seconds);      // the nearest beat to that time in the record
    void exportPads(unsigned mask, int bits, const std::string &program_name);
    ExportResult lastExport() const;

private:
    struct Job { enum Kind { DIG, REROLL, BARS, NUDGE, START, EXPORT } kind = DIG; int pad = 0; int value = 0; double t = 0; unsigned mask = 0; std::string a, b, c; std::vector<Recipe::Cut> cuts; };
    void queue(const Job &j);   // an edit: dropped when the pad number is out of range
    void run();
    void doDig(const Job &j);
    void prepRun();
    void cutPad(int i);                            // under no lock: reads pads_ / analysis_ through copies
    void doExport(const Job &j);
    int beatIndexAt(double t) const;
    void setStatus(const std::string &s);

    PadBank &bank_;
    SessionIO io_;
    std::string exportRoot_;
    mutable std::mutex m_;
    std::condition_variable cv_;
    std::vector<Job> jobs_;
    std::thread th_;
    struct Prepared { std::string url, file, title; Analysis a; };
    mutable std::mutex pm_;                        // the four below; never held together with m_
    std::condition_variable pcv_;
    std::string prepWant_, prepBusy_, prepFailed_;
    Prepared prep_;
    bool prepHold_ = false;                        // a dig runs: nothing new is started
    std::atomic<bool> prepCancel_{false};
    std::atomic<int> prepProgress_{0};
    std::thread prepTh_;
    std::atomic<bool> quit_{false}, cancel_{false};
    std::atomic<int> state_{IDLE}, progress_{0};
    std::string status_;
    // the record (guarded by m_)
    std::string file_, title_, note_;
    Analysis analysis_;
    std::vector<Pad> pads_;
    std::vector<int> padBeat_, padBeats_;          // each pad as a start beat and a length in beats (bars * 4)
    PadOptions opts_;
    uint32_t rerolls_ = 0;
    ExportResult export_;
    uint64_t digGen_ = 0;
    Recipe recipe_;                                // the record last asked for
    bool recipeDone_ = false;                      // its pads are in pads_
};

// the pad's file name in an export: "<tag> P3 Melodic 94 Am"
std::string pad_file_name(const std::string &tag, int pad, const Pad &p, double bpm);

} // namespace cd
