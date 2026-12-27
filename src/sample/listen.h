// What is playing when: how loud the drums, the bass, the voice and everything else are through a record, heard by a very small
// network (listen_weights.h, made by tools/listen/). Pure C++17, for a worker thread; tested by tests/listen_test.cpp.
#pragma once
#include <cstddef>
#include <vector>

namespace cd {

enum Part { PART_DRUMS, PART_BASS, PART_OTHER, PART_VOCALS, NPARTS };

struct Parts
{
    double step = 0;             // seconds per value
    std::vector<float> db;       // NPARTS values per step: level in dB against the record's own loud passages
    size_t steps() const { return db.size() / NPARTS; }
    // mean level (energy) of a part between two times, dB
    float level(Part p, double t0, double t1) const;
};

// mono samples at 11025 Hz (the network knows no other rate; anything else gives an empty answer)
Parts listen(const float *mono, size_t n, double sr);

} // namespace cd
