// See session.h.
#include "session.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/resource.h>
#include <sys/syscall.h>
#endif

namespace cd {

// ---- PadBank ----------------------------------------------------------------------------------------------------------------------
PadBank::PadBank()
{
    for (int i = 0; i < NPADS; ++i) { pending[i].store(nullptr); retired[i].store(nullptr); current[i] = nullptr; }
}
PadBank::~PadBank()
{
    for (int i = 0; i < NPADS; ++i) { delete pending[i].load(); delete retired[i].load(); delete current[i]; }
}
void PadBank::collect()
{
    for (int i = 0; i < NPADS; ++i) delete retired[i].exchange(nullptr);
}
void PadBank::publish(int pad, PadBuffer *b)
{
    if (pad < 0 || pad >= NPADS) { delete b; return; }
    collect();
    delete pending[pad].exchange(b);   // one the audio thread never took: nobody else has it
}
bool PadBank::adopt(int pad)
{
    if (!pending[pad].load(std::memory_order_acquire)) return false;
    if (current[pad] && retired[pad].load(std::memory_order_acquire)) return false;   // the session has not freed the last one yet: next block
    PadBuffer *b = pending[pad].exchange(nullptr, std::memory_order_acq_rel);
    if (!b) return false;
    if (current[pad]) retired[pad].store(current[pad], std::memory_order_release);
    current[pad] = b;
    return true;
}

// ---- helpers ----------------------------------------------------------------------------------------------------------------------
static bool mkdirs(const std::string &path)
{
    std::string cur;
    for (size_t i = 0; i < path.size(); ++i)
    {
        cur += path[i];
        if ((path[i] == '/' && i > 0) || i + 1 == path.size())
        {
            if (::mkdir(cur.c_str(), 0755) != 0 && errno != EEXIST) return false;
        }
    }
    return true;
}

static const char *role_word(const Pad &p)
{
    switch (p.role)
    {
    case ROLE_MELODIC: return "Melodic";
    case ROLE_FULLMIX: return "FullMix";
    case ROLE_BREAK: return "Break";
    case ROLE_BREAKDOWN: return "Breakdown";
    case ROLE_BASSLINE: return "Bassline";
    case ROLE_VOCAL: return "Vocal";
    case ROLE_WILD: return p.mod == MOD_REVERSE ? "WildRev" : p.mod == MOD_SLOW ? "WildSlow" : "Wild";
    default: return "Loop";
    }
}

std::string pad_file_name(const std::string &tag, int pad, const Pad &p, double bpm)
{
    char b[96];
    std::snprintf(b, sizeof b, "P%d %s", pad + 1, role_word(p));
    std::string s = tag.empty() ? std::string(b) : tag + " " + b;
    if (bpm > 0) s += " " + std::to_string((int)std::lround(bpm));
    const std::string k = key_name(p.key);
    if (!k.empty()) s += " " + k;
    return safe_name(s, 60);
}

// Cuts [t0, t1) of the record: with snap, decoded with a margin and both edges moved to the attack nearest the beat; then the wild
// card's mod and tidy edges. start/end return where it really starts and ends in the record. Playback and export use the same cut
// (export passes the snapped times back with snap off), so a pad exports exactly as it plays.
static bool cut_audio(const SessionIO &io, const std::string &file, double t0, double t1, int nbeats, int mod, bool snap,
                      std::vector<float> &out, double &bpm, double &start, double &end, double song_bpm = 0)
{
    if (t1 - t0 < 0.05 || !io.decode) return false;
    const double margin = snap ? 0.05 : 0.0;
    const double from = std::max(0.0, t0 - margin);
    std::vector<float> lr;
    std::string err;
    if (!io.decode(file, from, (t1 - from) + margin, PAD_SR, 2, lr, err) || lr.size() < 4) return false;
    const size_t n = lr.size() / 2;
    size_t a = (size_t)std::max(0.0, std::round((t0 - from) * PAD_SR)), e = std::min(n, (size_t)std::max(0.0, std::round((t1 - from) * PAD_SR)));
    if (snap)
    {
        std::vector<float> mid(n);
        for (size_t k = 0; k < n; ++k) mid[k] = 0.5f * (lr[k * 2] + lr[k * 2 + 1]);
        const size_t sa = (size_t)std::max(0.0, std::round(snap_onset(mid.data(), n, PAD_SR, t0 - from) * PAD_SR));
        const size_t se = std::min(n, (size_t)std::max(0.0, std::round(snap_onset(mid.data(), n, PAD_SR, t1 - from) * PAD_SR)));
        if (se > sa + 64) { a = sa; e = se; }
    }
    if (e <= a + 64) return false;
    out.assign(lr.begin() + (long)(a * 2), lr.begin() + (long)(e * 2));
    start = from + (double)a / PAD_SR;
    end = from + (double)e / PAD_SR;
    double secs = (double)(e - a) / PAD_SR;
    const size_t m = out.size() / 2;
    if (mod == MOD_REVERSE)
    {
        for (size_t k = 0; k < m / 2; ++k)
        {
            std::swap(out[k * 2], out[(m - 1 - k) * 2]);
            std::swap(out[k * 2 + 1], out[(m - 1 - k) * 2 + 1]);
        }
    }
    else if (mod == MOD_SLOW)
    {   // a 45 played at 33: everything slower and lower (linear interpolation)
        const double r = 0.74;
        const size_t len = (size_t)((double)m / r);
        std::vector<float> s(len * 2);
        for (size_t k = 0; k < len; ++k)
        {
            const double x = (double)k * r;
            const size_t x0 = std::min(m - 1, (size_t)x), x1 = std::min(m - 1, x0 + 1);
            const float f = (float)(x - (double)x0);
            for (size_t c = 0; c < 2; ++c) s[k * 2 + c] = out[x0 * 2 + c] * (1 - f) + out[x1 * 2 + c] * f;
        }
        out.swap(s);
        secs /= r;
    }
    tidy_edges(out, 2, PAD_SR);
    bpm = secs > 0 ? nbeats * 60.0 / secs : 0;
    if (song_bpm > 0) bpm = mod == MOD_SLOW ? song_bpm * 0.74 : song_bpm;   // one song, one tempo
    return true;
}

// ---- SampleSession ----------------------------------------------------------------------------------------------------------------
SampleSession::SampleSession(PadBank &bank) : bank_(bank) { th_ = std::thread(&SampleSession::run, this); prepTh_ = std::thread(&SampleSession::prepRun, this); }

SampleSession::~SampleSession()
{
    quit_.store(true);
    cancel_.store(true);
    prepCancel_.store(true);
    cv_.notify_all();
    { std::lock_guard<std::mutex> lk(pm_); }
    pcv_.notify_all();
    if (th_.joinable()) th_.join();
    if (prepTh_.joinable()) prepTh_.join();
}

void SampleSession::setIO(const SessionIO &io) { std::lock_guard<std::mutex> lk(m_); io_ = io; }
void SampleSession::setExportRoot(const std::string &d) { std::lock_guard<std::mutex> lk(m_); exportRoot_ = d; }
void SampleSession::setOptions(const PadOptions &o) { std::lock_guard<std::mutex> lk(m_); opts_ = o; }

void SampleSession::setStatus(const std::string &s) { std::lock_guard<std::mutex> lk(m_); status_ = s; }
std::string SampleSession::status() const { std::lock_guard<std::mutex> lk(m_); return status_; }
std::vector<Pad> SampleSession::pads() const { std::lock_guard<std::mutex> lk(m_); return pads_; }
Analysis SampleSession::analysis() const { std::lock_guard<std::mutex> lk(m_); return analysis_; }
std::vector<float> SampleSession::envelope() const { std::lock_guard<std::mutex> lk(m_); return analysis_.env; }
double SampleSession::duration() const { std::lock_guard<std::mutex> lk(m_); return analysis_.duration; }
ExportResult SampleSession::lastExport() const { std::lock_guard<std::mutex> lk(m_); return export_; }

std::string file_url(const std::string &path)
{
    std::string s = "file://";
    for (unsigned char c : path)
    {
        if (std::isalnum(c) || c == '/' || c == '.' || c == '_' || c == '-') s += (char)c;
        else { char b[4]; std::snprintf(b, sizeof b, "%%%02X", c); s += b; }
    }
    return s;
}

std::string url_path(const std::string &url)
{
    if (url.compare(0, 8, "file:///") != 0) return "";
    std::string s;
    for (size_t i = 7; i < url.size(); ++i)
    {
        if (url[i] == '%' && i + 2 < url.size() && std::isxdigit((unsigned char)url[i + 1]) && std::isxdigit((unsigned char)url[i + 2]))
        {
            const long c = std::strtol(url.substr(i + 1, 2).c_str(), nullptr, 16);
            if (c == 0) return "";
            s += (char)c;
            i += 2;
        }
        else s += url[i];
    }
    return s;
}

static std::string one_line(std::string s, bool pack)   // a note has line breaks: packed as \x1f
{
    for (char &c : s)
    {
        if (pack && c == '\n') c = '\x1f';
        else if (!pack && c == '\x1f') c = '\n';
        else if (pack && c == '\r') c = ' ';
    }
    return s;
}

std::string Recipe::text() const
{
    std::string s = "1\n" + one_line(url, true) + "\n" + one_line(title, true) + "\n" + one_line(note, true) + "\n";
    for (const Cut &c : cuts)   // whole milliseconds: no decimal point for a locale to change
        s += std::to_string((long long)std::llround(c.start * 1000)) + " " + std::to_string(c.beats) + " " + std::to_string(c.mod) + " " + std::to_string(c.role) + "\n";
    return s;
}

bool Recipe::parse(const std::string &s, Recipe &r)
{
    std::vector<std::string> l;
    for (size_t p = 0; p < s.size();)
    {
        const size_t e = s.find('\n', p);
        if (e == std::string::npos) break;
        l.push_back(s.substr(p, e - p));
        p = e + 1;
    }
    if (l.size() < 4 || l[0] != "1" || l[1].empty()) return false;
    Recipe q;
    q.url = l[1];
    q.title = one_line(l[2], false);
    q.note = one_line(l[3], false);
    for (size_t i = 4; i < l.size() && q.cuts.size() < (size_t)NPADS; ++i)
    {
        long long ms = 0;
        Cut c;
        if (std::sscanf(l[i].c_str(), "%lld %d %d %d", &ms, &c.beats, &c.mod, &c.role) != 4) break;
        c.start = (double)std::max(0LL, std::min(ms, 86400000LL)) / 1000.0;
        c.beats = std::max(2, std::min(64, c.beats));
        if (c.mod < MOD_NONE || c.mod > MOD_SLOW) c.mod = MOD_NONE;
        if (c.role < ROLE_LOOP || c.role >= NROLES) c.role = ROLE_LOOP;
        q.cuts.push_back(c);
    }
    if (q.cuts.size() != (size_t)NPADS) q.cuts.clear();
    r = q;
    return true;
}

Recipe SampleSession::recipe() const
{
    std::lock_guard<std::mutex> lk(m_);
    Recipe r = recipe_;
    if (!recipeDone_ || pads_.size() != (size_t)NPADS || analysis_.beats.empty()) return r;
    r.title = title_;
    r.cuts.clear();
    for (size_t i = 0; i < (size_t)NPADS; ++i)
    {
        Recipe::Cut c;
        c.start = analysis_.beats[(size_t)std::max(0, std::min((int)analysis_.beats.size() - 1, padBeat_[i]))];
        c.beats = padBeats_[i];
        c.mod = pads_[i].mod;
        c.role = pads_[i].role;
        r.cuts.push_back(c);
    }
    return r;
}

void SampleSession::dig(const std::string &url, const std::string &title, const std::string &note)
{
    Recipe r;
    r.url = url; r.title = title; r.note = note;
    restore(r);
}

void SampleSession::restore(const Recipe &r)
{
    std::lock_guard<std::mutex> lk(m_);
    recipe_ = r;
    recipeDone_ = false;
    cancel_.store(true);   // the one running stops; everything queued for it goes
    jobs_.clear();
    Job j;
    j.a = r.url; j.b = r.title; j.c = r.note; j.cuts = r.cuts;
    jobs_.push_back(j);
    cv_.notify_all();
}
void SampleSession::cancel()
{
    std::lock_guard<std::mutex> lk(m_);
    cancel_.store(true);
    jobs_.clear();
    cv_.notify_all();
}

void SampleSession::queue(const Job &j)
{
    if (j.kind != Job::EXPORT && (j.pad < 0 || j.pad >= NPADS)) return;
    std::lock_guard<std::mutex> lk(m_);
    jobs_.push_back(j);
    cv_.notify_all();
}
void SampleSession::reroll(int pad) { Job j; j.kind = Job::REROLL; j.pad = pad; queue(j); }
void SampleSession::setLength(int pad, int beats) { Job j; j.kind = Job::BARS; j.pad = pad; j.value = beats; queue(j); }
int SampleSession::lengthBeats(int pad) const
{
    std::lock_guard<std::mutex> lk(m_);
    return pad >= 0 && pad < (int)padBeats_.size() ? padBeats_[(size_t)pad] : 16;
}
void SampleSession::nudge(int pad, int beats) { Job j; j.kind = Job::NUDGE; j.pad = pad; j.value = beats; queue(j); }
void SampleSession::setStartAt(int pad, double t) { Job j; j.kind = Job::START; j.pad = pad; j.t = t; queue(j); }
void SampleSession::exportPads(unsigned mask, int bits, const std::string &name)
{
    Job j;
    j.kind = Job::EXPORT; j.mask = mask; j.value = bits; j.a = name;
    queue(j);
}

void SampleSession::run()
{
    while (!quit_.load())
    {
        Job j;
        {
            std::unique_lock<std::mutex> lk(m_);
            cv_.wait_for(lk, std::chrono::milliseconds(200), [&] { return quit_.load() || !jobs_.empty(); });
            if (quit_.load()) return;
            if (jobs_.empty()) { lk.unlock(); bank_.collect(); continue; }
            j = jobs_.front();
            jobs_.erase(jobs_.begin());
            if (j.kind == Job::DIG) cancel_.store(false);
        }
        bank_.collect();
        if (j.kind == Job::DIG) { doDig(j); continue; }
        if (!ready()) continue;   // an edit with no record (or one being dug): nothing to do
        if (j.kind == Job::EXPORT) { doExport(j); continue; }
        {
            std::lock_guard<std::mutex> lk(m_);
            const int i = j.pad;
            const int nbeats = (int)analysis_.beats.size();
            switch (j.kind)
            {
            case Job::REROLL:
                if (reroll_pad(analysis_, pads_, i, opts_.seed * 7919u + ++rerolls_, padBeats_[(size_t)i] / 4))
                    padBeat_[(size_t)i] = analysis_.downbeat + 4 * pads_[(size_t)i].bar;
                break;
            case Job::BARS:
            {
                const int beats = std::max(2, std::min(64, j.value));
                padBeats_[(size_t)i] = beats;
                pads_[(size_t)i].bars = std::max(1, beats / 4);
                break;
            }
            case Job::NUDGE: padBeat_[(size_t)i] = std::max(0, std::min(nbeats - 2, padBeat_[(size_t)i] + j.value)); break;
            case Job::START: padBeat_[(size_t)i] = beatIndexAt(j.t); break;
            default: break;
            }
        }
        cutPad(j.pad);
    }
}

int SampleSession::beatIndexAt(double t) const   // under m_
{
    const auto &b = analysis_.beats;
    if (b.empty()) return 0;
    const auto it = std::lower_bound(b.begin(), b.end(), t);
    int k = (int)(it - b.begin());
    if (k > 0 && (k == (int)b.size() || t - b[(size_t)k - 1] < b[(size_t)k] - t)) --k;
    return std::max(0, std::min((int)b.size() - 2, k));
}

// The local file of a record: fetched, or already on a drive. "" with why when there is none (cancel: why is empty).
static std::string get_file(const SessionIO &io, const std::string &url, std::string &title, std::string &why, const std::function<void(int)> &progress,
                            const std::atomic<bool> &cancel)
{
    why.clear();
    if (!url.empty() && url[0] == '/') return url;
    if (url.compare(0, 8, "file:///") == 0)
    {
        const std::string file = url_path(url);
        if (file.empty() || access(file.c_str(), R_OK) != 0) { why = "FILE NOT FOUND - IS ITS DRIVE IN?"; return ""; }
        return file;
    }
    if (!io.fetch) { why = "NO FETCHER"; return ""; }
    std::string err;
    const std::string file = io.fetch(url, title, err, progress, cancel);
    if (cancel.load()) return "";
    if (file.empty()) why = "FETCH FAILED: " + err;
    return file;
}

void SampleSession::prepare(const std::string &url)
{
    std::lock_guard<std::mutex> lk(pm_);
    if (url == prepWant_) return;
    prepWant_ = url;
    prepFailed_.clear();
    if (!prepBusy_.empty() && prepBusy_ != url) prepCancel_.store(true);
    pcv_.notify_all();
}

bool SampleSession::prepared(const std::string &url) const { std::lock_guard<std::mutex> lk(pm_); return !url.empty() && prep_.url == url; }

void SampleSession::prepRun()
{
#ifdef __linux__
    setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 10);   // this thread, and the fetch and ffmpeg it starts: after everything else
#endif
    for (;;)
    {
        std::string url;
        {
            std::unique_lock<std::mutex> lk(pm_);
            pcv_.wait(lk, [&] { return quit_.load() || (!prepHold_ && !prepWant_.empty() && prepWant_ != prep_.url && prepWant_ != prepFailed_); });
            if (quit_.load()) return;
            url = prepBusy_ = prepWant_;
            prepCancel_.store(false);
            prepProgress_.store(0);
        }
        SessionIO io;
        { std::lock_guard<std::mutex> lk(m_); io = io_; }
        Prepared p;
        std::string why, err;
        bool ok = false;
        const std::string file = get_file(io, url, p.title, why, [&](int v) { prepProgress_.store(v); }, prepCancel_);
        std::vector<float> mono;
        if (!file.empty() && !prepCancel_.load() && io.decode && io.decode(file, 0, 0, 11025, 1, mono, err) && !prepCancel_.load())
        {
            p.a = analyze(mono.data(), mono.size(), 11025.0);
            p.url = url;
            p.file = file;
            ok = true;
        }
        std::lock_guard<std::mutex> lk(pm_);
        if (ok) prep_ = std::move(p);
        else if (!prepCancel_.load()) prepFailed_ = url;     // once is enough: its own dig says what is wrong
        prepBusy_.clear();
        pcv_.notify_all();
    }
}

void SampleSession::doDig(const Job &j)
{
    struct Hold
    {
        SampleSession &s;
        explicit Hold(SampleSession &x) : s(x) { std::lock_guard<std::mutex> lk(s.pm_); s.prepHold_ = true; }
        ~Hold() { { std::lock_guard<std::mutex> lk(s.pm_); s.prepHold_ = false; } s.pcv_.notify_all(); }
    } hold(*this);
    SessionIO io;
    PadOptions o;
    {
        std::lock_guard<std::mutex> lk(m_);
        io = io_;
        o = opts_;
        ++digGen_;
        pads_.clear();
        analysis_ = Analysis();
        file_.clear();
        title_ = j.b;
        note_ = j.c;
        rerolls_ = 0;
    }
    auto fail = [&](const std::string &why) { state_.store(FAILED); setStatus(why); };
    state_.store(FETCHING);
    progress_.store(0);
    std::string file, title = j.b, err;
    Analysis a;
    bool have = false;
    {   // prepared ahead, or being prepared right now: wait for that rather than start again. Another one gives way.
        std::unique_lock<std::mutex> lk(pm_);
        if (prepWant_ == j.a) prepWant_.clear();       // it is here now: not to be made ready once more
        if (!prepBusy_.empty() && prepBusy_ != j.a) prepCancel_.store(true);
        while (prepBusy_ == j.a && !j.a.empty() && !cancel_.load())
        {
            const int v = prepProgress_.load();
            progress_.store(v);
            lk.unlock();
            setStatus(v > 0 && v < 100 ? "FETCHING " + std::to_string(v) + "%" : "LISTENING FOR THE BEAT");
            lk.lock();
            pcv_.wait_for(lk, std::chrono::milliseconds(100));
        }
        if (prep_.url == j.a && !j.a.empty() && !cancel_.load())
        {
            file = prep_.file;
            if (title.empty()) title = prep_.title;
            a = std::move(prep_.a);
            prep_ = Prepared();
            have = access(file.c_str(), R_OK) == 0 || j.a.compare(0, 4, "http") == 0;
        }
    }
    if (cancel_.load()) { state_.store(IDLE); setStatus(""); return; }
    if (!have)
    {
        setStatus("FETCHING THE RECORD");
        std::string why;
        file = get_file(io, j.a, title, why, [&](int p) { progress_.store(p); setStatus("FETCHING " + std::to_string(p) + "%"); }, cancel_);
        if (cancel_.load()) { state_.store(IDLE); setStatus(""); return; }
        if (file.empty()) { fail(why); return; }
        state_.store(ANALYSING);
        setStatus("LISTENING FOR THE BEAT");
        std::vector<float> mono;
        if (!io.decode || !io.decode(file, 0, 0, 11025, 1, mono, err)) { fail("DECODE FAILED: " + err); return; }
        if (cancel_.load()) { state_.store(IDLE); setStatus(""); return; }
        a = analyze(mono.data(), mono.size(), 11025.0);
    }
    std::vector<Pad> pads = pick_pads(a, o);
    if (pads.size() != NPADS) { fail(a.bars.empty() ? "NO BEAT FOUND IN THIS RECORD" : "TOO SHORT TO SAMPLE"); return; }
    {
        std::lock_guard<std::mutex> lk(m_);
        file_ = file;
        if (title_.empty()) title_ = title;
        analysis_ = a;
        pads_ = pads;
        padBeat_.assign(NPADS, 0);
        padBeats_.assign(NPADS, 4);
        for (int i = 0; i < NPADS; ++i)
        {
            padBeat_[(size_t)i] = a.downbeat + 4 * pads[(size_t)i].bar;
            padBeats_[(size_t)i] = 4 * pads[(size_t)i].bars;
            if (j.cuts.size() == (size_t)NPADS)
            {   // a saved record: its pads go back where they were
                const Recipe::Cut &c = j.cuts[(size_t)i];
                padBeat_[(size_t)i] = beatIndexAt(c.start);
                padBeats_[(size_t)i] = c.beats;
                pads_[(size_t)i].mod = c.mod;
                pads_[(size_t)i].role = c.role;
                pads_[(size_t)i].bars = std::max(1, c.beats / 4);
            }
        }
        if (!cancel_.load()) recipeDone_ = true;   // cancelled here: recipe_ is already the next record's
    }
    state_.store(CUTTING);
    for (int i = 0; i < NPADS && !cancel_.load(); ++i)
    {
        progress_.store(i * 100 / NPADS);
        setStatus("CUTTING PAD " + std::to_string(i + 1) + " OF 8");
        cutPad(i);
    }
    if (cancel_.load()) { state_.store(IDLE); setStatus(""); return; }
    char b[64];
    const std::string k = key_name(a.key);
    std::snprintf(b, sizeof b, "%.1f BPM%s%s  READY", a.bpm, k.empty() ? "" : "  ", k.c_str());
    state_.store(READY);
    progress_.store(100);
    setStatus(b);
}

// Cuts pad i (cut_audio, snapped) and publishes it to the audio thread; the pad's times follow the snapped cut.
void SampleSession::cutPad(int i)
{
    std::string file;
    double t0, t1;
    int nb, mod;
    SessionIO io;
    {
        std::lock_guard<std::mutex> lk(m_);
        if (i < 0 || i >= (int)pads_.size() || analysis_.beats.size() < 2) return;
        const auto &b = analysis_.beats;
        const int s = std::max(0, std::min((int)b.size() - 2, padBeat_[(size_t)i]));
        nb = std::max(1, padBeats_[(size_t)i]);
        const double period = 60.0 / std::max(30.0, analysis_.bpm);
        t0 = b[(size_t)s];
        t1 = s + nb < (int)b.size() ? b[(size_t)(s + nb)] : b.back() + (s + nb - ((int)b.size() - 1)) * period;
        t1 = std::min(t1, analysis_.duration);
        file = file_;
        io = io_;
        mod = pads_[(size_t)i].mod;
    }
    PadBuffer *buf = new PadBuffer;
    double start = 0, end = 0;
    if (!cut_audio(io, file, t0, t1, nb, mod, true, buf->lr, buf->bpm, start, end, analysis_.bpm)) { delete buf; return; }
    {
        std::lock_guard<std::mutex> lk(m_);
        if (i < (int)pads_.size())
        {
            Pad &q = pads_[(size_t)i];
            q.start = start;
            q.end = end;
            q.bars = std::max(1, nb / 4);
            q.bar = std::max(0, (padBeat_[(size_t)i] - analysis_.downbeat) / 4);
            q.key = key_of_bars(analysis_, q.bar, q.bars);
        }
    }
    bank_.publish(i, buf);
}

void SampleSession::doExport(const Job &j)
{
    std::string root, title, note, file;
    std::vector<Pad> pads;
    Analysis a;
    {
        std::lock_guard<std::mutex> lk(m_);
        root = exportRoot_;
        title = title_;
        note = note_;
        pads = pads_;
        a = analysis_;
        file = file_;
    }
    const State was = (State)state_.load();
    state_.store(EXPORTING);
    ExportResult r;
    auto done = [&](const std::string &status) {
        std::lock_guard<std::mutex> lk(m_);
        export_ = r;
        status_ = status;
        state_.store(was == EXPORTING ? READY : was);
    };
    if (root.empty()) { r.error = "NO FOLDER TO EXPORT TO"; done(r.error); return; }
    char stamp[32];
    const std::time_t now = std::time(nullptr);
    std::tm tmv;
    localtime_r(&now, &tmv);
    std::strftime(stamp, sizeof stamp, "%Y-%m-%d %H%M", &tmv);
    const std::string tag = safe_name(title, 24);
    r.folder = root + "/CrateDigger/" + std::string(stamp) + (tag.empty() ? "" : " " + safe_name(title, 40));
    if (!mkdirs(r.folder)) { r.error = "CANNOT MAKE THE EXPORT FOLDER"; done(r.error); return; }
    std::vector<std::string> names((size_t)NPADS);
    std::string table;
    for (int i = 0; i < NPADS; ++i)
    {
        if (!(j.mask & (1u << i)) || i >= (int)pads.size()) continue;
        setStatus("EXPORTING PAD " + std::to_string(i + 1));
        // cut it again at its snapped times (the same audio the pad plays): the session keeps no second copy
        const Pad &p = pads[(size_t)i];
        std::vector<float> lr;
        double bpm = 0, st = 0, en = 0;
        int nb;
        SessionIO io;
        {
            std::lock_guard<std::mutex> lk(m_);
            io = io_;
            nb = std::max(1, padBeats_[(size_t)i]);
        }
        if (!cut_audio(io, file, p.start, p.end, nb, p.mod, false, lr, bpm, st, en, a.bpm)) { r.error = "CANNOT CUT PAD " + std::to_string(i + 1); continue; }
        WavInfo w;
        w.bits = j.value == 24 ? 24 : 16;
        w.bpm = bpm;
        w.key = p.key;
        w.bars = p.bars;
        w.loop = true;   // every pad is a loop (the MPC loops it only when the pad is set to)
        names[(size_t)i] = pad_file_name(tag, i, p, bpm);
        std::string err;
        if (!write_wav(r.folder + "/" + names[(size_t)i] + ".wav", lr.data(), lr.size() / 2, w, &err)) { r.error = err; names[(size_t)i].clear(); continue; }
        ++r.written;
        char row[200];
        std::snprintf(row, sizeof row, "Pad %d  %-8s  %d:%05.2f - %d:%05.2f  %d bar%s  %.1f BPM  %s\n", i + 1, role_name(p.role),
                      (int)p.start / 60, std::fmod(p.start, 60.0), (int)p.end / 60, std::fmod(p.end, 60.0), p.bars, p.bars == 1 ? "" : "s",
                      bpm, key_name(p.key).c_str());
        table += row;
    }
    if (r.written == 0) { if (r.error.empty()) r.error = "NOTHING EXPORTED"; done(r.error); return; }
    const std::string prog = j.a.empty() ? (tag.empty() ? "CrateDigger Kit" : tag + " Kit") : j.a;
    std::string err;
    if (!write_xpm(r.folder + "/" + safe_name(prog, 40) + ".xpm", safe_name(prog, 40), names, &err)) r.error = err;
    {   // the source note: where every pad came from (for finding the record again, and for clearing a sample)
        FILE *f = std::fopen((r.folder + "/Source.txt").c_str(), "w");
        if (f)
        {
            std::fprintf(f, "Crate Digger export\n\nRecord: %s\n%s\n\nTempo %.2f BPM, key %s, tuning %+.0f cents\n\n%s", title.c_str(), note.c_str(),
                         a.bpm, key_name(a.key).empty() ? "unknown" : key_name(a.key).c_str(), a.tuning_cents, table.c_str());
            std::fclose(f);
        }
    }
    r.ok = r.error.empty();
    done("EXPORTED " + std::to_string(r.written) + (r.written == 1 ? " PAD" : " PADS"));
}

} // namespace cd
