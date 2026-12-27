// Crate Digger SAMPLE tab: analysis of one record (mono, low rate) and the eight pads it suggests.
// Pure C++17, no allocation on the audio thread: run it on a worker. Tested offline by tests/analysis_test.cpp.
//
// analyze()   tempo, the beat grid (dynamic programming beat tracker), bars (4/4, downbeat from the low band), the key with the
//             record's tuning offset (vinyl rips are often off pitch), and features per bar (level, drum vs. tonal content, bass,
//             harmony, timbre).
// pick_pads() a drum BREAK, a BREAKDOWN (the drums or the bass are out), the BASSLINE, a MELODIC stretch (for Pitch to MIDI), a VOCAL,
//             a FULL MIX (for Auto Sample Kit) and two LOOPs, from what listen.h hears. A record without one of them gets a LOOP there.
// reroll_pad() another choice for one pad of the same role.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace cd {

struct Bar
{
    double start = 0, end = 0;   // seconds
    float db = -120;             // level, dBFS (RMS)
    float perc = 0;              // drum share of the energy, 0..1 (listen.h)
    float tonal = 0;             // how clearly pitched (chroma peakiness), 0..1
    float bass = 0;              // share of the energy under 150 Hz
    float onset = 0;             // mean onset strength
    float chroma[12] = {};       // pitch classes, unit length
    float bands[6] = {};         // spectral shape (log energy per band, mean removed)
    bool valid = false;          // loud enough to sample
    float part[2][4] = {};       // first and second half: level of the drums, bass, other parts and vocals (listen.h), dB against the loud bars
};

// saved with a record: append only. WILD is no longer picked; records saved before 3.1 have one
enum PadRole { ROLE_LOOP, ROLE_MELODIC, ROLE_FULLMIX, ROLE_BREAK, ROLE_WILD, ROLE_BREAKDOWN, ROLE_BASSLINE, ROLE_VOCAL, NROLES };
enum PadMod { MOD_NONE, MOD_REVERSE, MOD_SLOW };   // SLOW: a 45 played at 33 (x 0.74)

struct Pad
{
    int role = ROLE_LOOP;
    int bar = 0, bars = 0;       // first bar and length, in Analysis::bars
    double start = 0, end = 0;   // seconds (the bar starts, snapped to the transient)
    int mod = MOD_NONE;
    int key = -1;                // this stretch's key (key_name), -1 unknown
    float score = 0;
};

struct Analysis
{
    double sr = 0, duration = 0;
    double bpm = 0;              // average over the beat grid
    float bpm_conf = 0;          // 0..1
    std::vector<double> beats;   // seconds
    int downbeat = 0;            // index into beats of the first bar's first beat
    std::vector<Bar> bars;
    int key = -1;                // 0..11 major (C..B), 12..23 minor; -1 unknown
    float key_conf = 0;          // correlation margin, 0..1
    float tuning_cents = 0;      // the record's offset from A440, -50..50
    std::vector<float> env;      // the whole record's loudness in ENV_COLS columns, 0..1 (the SAMPLE tab's waveform)
};

constexpr int ENV_COLS = 104;

struct PadOptions
{
    int loop_bars = 4, break_bars = 2;
    uint32_t seed = 1;           // re-rolls
};

// mono samples at sr (11025 Hz is plenty; any rate from 8 kHz works)
Analysis analyze(const float *mono, size_t n, double sr);
std::vector<Pad> pick_pads(const Analysis &a, const PadOptions &o);   // always 8 when the record has a bar, else empty
bool reroll_pad(const Analysis &a, std::vector<Pad> &pads, int idx, uint32_t seed, int bars);
int key_of_bars(const Analysis &a, int bar, int nbars, float *conf = nullptr);
std::string key_name(int key);   // "Am", "Eb", "" for -1
const char *role_name(int role);

// sample-accurate cut: the onset nearest t (within +-win seconds) in a mono buffer, else t
// how well bars [bar, bar + bars) fit a role, in dB: above 0 they do (tests, tools)
float role_margin(const Analysis &a, int role, int bar, int bars);
double snap_onset(const float *mono, size_t n, double sr, double t, double win = 0.035);

} // namespace cd
