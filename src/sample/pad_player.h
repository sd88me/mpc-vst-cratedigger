// Crate Digger SAMPLE tab: the eight pads as an instrument, on the audio thread. No locks, no allocation in process().
// Each pad has one voice: a hit (re)starts it, now or on the MPC's next beat or bar; ONE SHOT plays to the end, HOLD stops on release,
// LOOP loops while held (a tap on the screen latches HOLD and LOOP: tap again to stop). LOCK follows the project tempo by varispeed (pitch moves with it, as a
// turntable's would). Tested offline by tests/pad_player_test.cpp.
#pragma once
#include "session.h"

#include <atomic>

namespace cd {

enum PadMode { PAD_ONESHOT, PAD_HOLD, PAD_LOOP };
enum Quantize { Q_OFF, Q_BEAT, Q_BAR };

struct Clock
{
    bool valid = false, playing = false;
    double bpm = 120.0;      // the project's tempo
    double ppq = 0.0;        // quarter notes since the song start, at the block's first frame
};

class PadPlayer
{
public:
    explicit PadPlayer(PadBank &bank) : bank_(bank) {}

    // settings: any thread
    std::atomic<int> quantize{Q_OFF};
    std::atomic<bool> lock{false};
    std::atomic<bool> choke{false};      // one pad at a time: a pad that starts cuts the others off (the plugin turns it on by default)
    std::atomic<float> gain{1.0f};

    // counters for the log (relaxed; any thread reads): screen hits taken, MIDI note ons / offs, buffers adopted
    std::atomic<unsigned> nHits{0}, nOn{0}, nOff{0}, nAdopt{0};
    unsigned playingMask() const { unsigned m = 0; for (int i = 0; i < NPADS; ++i) if (playing_[i].load(std::memory_order_relaxed)) m |= 1u << i; return m; }

    void setMode(int pad, int m) { if (pad >= 0 && pad < NPADS) mode_[pad].store(m, std::memory_order_relaxed); }   // each pad has its own
    void setAllModes(int m) { for (int i = 0; i < NPADS; ++i) setMode(i, m); }
    int modeOf(int pad) const { return mode_[pad].load(std::memory_order_relaxed); }

    // a tap on the screen (any thread), played on the next block. The MPC tells a plugin only that a screen button went down (its value comes
    // straight back to 0), so a tap cannot hold a pad: on a HOLD or LOOP pad the first tap starts it and the next stops it.
    void hit(int pad, float vel = 1.0f);

    // audio thread. A block's pad events (from MIDI), in time order: a note on or off for a pad at a frame of the block.
    struct Event { int offset = 0, pad = 0; float vel = 1.0f; bool on = true; };
    void allOff();
    // adds the pads into L / R (n frames at sr)
    void process(float *L, float *R, int n, double sr, const Clock &clk, const Event *ev = nullptr, int nev = 0);
    bool playing(int pad) const { return pad >= 0 && pad < NPADS && playing_[pad].load(std::memory_order_relaxed); }

private:
    struct Voice
    {
        bool on = false;         // sounding
        bool waiting = false;    // hit, waiting for the next beat / bar
        bool held = false;       // the key is down (or a LOOP pad toggled on from the screen)
        bool releasing = false;
        double pos = 0;          // frames into the buffer
        double startPpq = 0;     // waiting: where it starts
        float vel = 1, env = 1, ramp = 1;
    };
    void hitAt(int pad, float vel, int offset, bool screen, const Clock &clk, double ppqPerFrame, int *startAt);
    void releaseAt(int pad);
    void chokeOthers(int pad);
    int startFrame(const Voice &v, int from, double sr, const Clock &clk) const;   // a waiting voice: the frame of this block it starts on
    void render(int pad, float *L, float *R, int from, int n, double sr, const Clock &clk);
    PadBank &bank_;
    Voice v_[NPADS];
    std::atomic<int> mode_[NPADS] = {};
    std::atomic<int> hits_[NPADS] = {};
    std::atomic<bool> playing_[NPADS] = {};
};

} // namespace cd
