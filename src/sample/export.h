// Crate Digger SAMPLE tab: writing pads for the MPC. Formats from inMusic's mpc-sdk (features/formats/wav-metadata and
// features/formats/programs, "Initial SDK version released with MPC 3.11"):
//   WAV   fmt, atem (key, region, bars), smpl (+ Akai extension: region, loop), meta (tempo), data last; every chunk even-sized.
//   XPM   a legacy XML drum program: MPC 3 loads it and finds each <SampleName>.wav beside it.
// Tested offline by tests/export_test.cpp.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace cd {

struct WavInfo
{
    int sr = 44100;
    int channels = 2;
    int bits = 16;          // 16 or 24
    double bpm = 0;         // 0: no tempo (no meta chunk)
    int key = -1;           // analysis key (0..11 major, 12..23 minor), -1: none (no key in atem)
    int bars = 0;           // atem numBars, 0: unknown (written as 2, the MPC's default)
    bool loop = true;       // forward loop over the whole sample
};

// interleaved float frames (-1..1, clipped) to a WAV the MPC reads with its tempo, key and loop. Writes `path`.tmp, then renames.
bool write_wav(const std::string &path, const float *frames, size_t nframes, const WavInfo &w, std::string *err = nullptr);

// the edges of a cut: the start moved to the nearest zero crossing within 1 ms, then a 1 ms fade in and a 3 ms fade out.
// Returns the frames dropped at the start.
size_t tidy_edges(std::vector<float> &frames, int channels, int sr);

// a drum program: pad i (A01..) plays samples[i] (a sample name without .wav, beside the program; "" leaves the pad empty)
bool write_xpm(const std::string &path, const std::string &program, const std::vector<std::string> &samples, std::string *err = nullptr);

// a name safe for a file and for the MPC's browser: letters, digits, space, '_', '-' and '#' (F#m) only, at most `max` characters
std::string safe_name(const std::string &s, size_t max);

// atem's spelling of a key: note ("A#", sharps only) and scale ("Major" / "Natural Minor")
void atem_key(int key, std::string &note, std::string &scale);

} // namespace cd
