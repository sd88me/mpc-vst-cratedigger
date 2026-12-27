// Offline test of src/sample/listen.cpp: on a made-up signal it says what the network says in Python (tools/listen/export_weights.py wrote
// down the answers), in one go or cut into chunks, and it copes with silence, short and odd input. Prints OK.
#include "../src/sample/listen.h"
#include "listen_expected.h"
#include <cmath>
#include <cstdio>
#include <vector>

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); ++fails; } } while (0)

int main()
{
    const int SR = 11025;
    std::vector<float> x((size_t)SR * 40);
    long long r = 1;
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double t = (double)i / SR, h = std::fmod(t, 0.5), w = 2 * M_PI;
        r = r * 16807 % 2147483647;
        x[i] = (float)(0.5 * std::exp(-h * 25) * std::sin(w * 60 * h) + (t > 10 ? 0.2 * std::sin(w * 98 * t) : 0)
                       + (std::fmod(t, 16) > 8 ? 0.1 * (std::sin(w * 392 * t) + std::sin(w * 494 * t)) : 0) + 0.05 * ((double)r / 2147483647.0 - 0.5) * std::exp(-std::fmod(t, 0.25) * 40));
    }
    const cd::Parts p = cd::listen(x.data(), x.size(), SR);
    const size_t n = sizeof EXPECTED / sizeof EXPECTED[0];
    CHECK(p.steps() == n, "%zu steps, want %zu", p.steps(), n);
    CHECK(std::fabs(p.step - 0.32) < 1e-9, "a step is %.3f s", p.step);
    double sum = 0, worst = 0;
    for (size_t i = 0; i < n && i < p.steps(); ++i)
        for (int k = 0; k < cd::NPARTS; ++k) { const double d = std::fabs(p.db[i * cd::NPARTS + k] - EXPECTED[i][k]); sum += d; worst = std::max(worst, d); }
    std::printf("against Python: %.2f dB apart on average, %.2f at most\n", sum / (double)(n * cd::NPARTS), worst);
    // the weights here are rounded to whole numbers, so a little apart; another network is 5 dB off
    CHECK(sum / (double)(n * cd::NPARTS) < 1.0 && worst < 8.0, "not the answers of the Python network");
    CHECK(std::fabs(p.level(cd::PART_DRUMS, 1.0, 1.1) - p.db[3 * cd::NPARTS]) < 0.01, "level() reads the wrong step");
    CHECK(p.level(cd::PART_DRUMS, 1e6, 2e6) < 20, "level() past the end");
    std::vector<float> q((size_t)SR * 3, 0.0f);
    CHECK(cd::listen(q.data(), q.size(), SR).steps() == 0, "silence has parts");
    CHECK(cd::listen(x.data(), 100, SR).steps() == 0 && cd::listen(nullptr, 0, SR).steps() == 0, "short input");
    CHECK(cd::listen(x.data(), x.size(), 22050).steps() == 0, "a rate the network does not know");
    CHECK(cd::listen(x.data(), (size_t)SR + 1, SR).steps() > 0, "one second");
    if (fails) { std::printf("%d failures\n", fails); return 1; }
    std::printf("OK\n");
    return 0;
}
