// Synthetic records for the sample tests: drums (kick, snare, hats), chords and bass on a known grid, at any sample rate.
#pragma once
#include <cmath>
#include <vector>

static const double PI = 3.14159265358979323846;

struct Synth
{
    std::vector<float> s;
    double bpm, lead, cents, SR;
    unsigned rng = 12345;
    Synth(double bpm_, double lead_, int bars, double cents_, double sr = 11025.0) : bpm(bpm_), lead(lead_), cents(cents_), SR(sr)
    {
        s.assign((size_t)((lead + bars * bar() + 2.0) * SR), 0.0f);
    }
    double beat() const { return 60.0 / bpm; }
    double bar() const { return 4.0 * beat(); }
    double at(int barno, double beatno) const { return lead + barno * bar() + beatno * beat(); }
    float noise() { rng = rng * 1664525u + 1013904223u; return (float)((rng >> 8) * (1.0 / 8388608.0) - 1.0); }
    double hz(int midi) const { return 440.0 * std::pow(2.0, (midi - 69 + cents / 100.0) / 12.0); }
    void kick(double t, float g)
    {
        double ph = 0;
        for (size_t i = (size_t)(t * SR), k = 0; k < (size_t)(0.3 * SR) && i < s.size(); ++i, ++k)
        {
            const double x = k / SR, f = 50.0 + 90.0 * std::exp(-x * 30.0);
            ph += 2 * PI * f / SR;
            s[i] += g * 0.8f * (float)(std::sin(ph) * std::exp(-x * 9.0));
        }
    }
    void snare(double t, float g)
    {
        for (size_t i = (size_t)(t * SR), k = 0; k < (size_t)(0.2 * SR) && i < s.size(); ++i, ++k)
        {
            const double x = k / SR;
            s[i] += g * (float)((0.45 * noise() + 0.25 * std::sin(2 * PI * 185 * x)) * std::exp(-x * 22.0));
        }
    }
    void hat(double t, float g)
    {
        float last = 0;
        for (size_t i = (size_t)(t * SR), k = 0; k < (size_t)(0.05 * SR) && i < s.size(); ++i, ++k)
        {
            const float nz = noise();
            s[i] += g * 0.25f * (nz - last) * (float)std::exp(-(k / SR) * 90.0);
            last = nz;
        }
    }
    void tone(double t, double dur, int midi, float g, int harm)
    {
        const double f = hz(midi);
        for (size_t i = (size_t)(t * SR), k = 0; k < (size_t)(dur * SR) && i < s.size(); ++i, ++k)
        {
            const double x = k / SR, env = std::min(1.0, x / 0.02) * std::min(1.0, (dur - x) / 0.05);
            double v = 0;
            for (int h = 1; h <= harm; ++h) v += std::sin(2 * PI * f * h * x) / h;
            s[i] += g * (float)(v * env);
        }
    }
    void drums(int b, float g)
    {
        kick(at(b, 0), g); kick(at(b, 2), g); kick(at(b, 2.5), g * 0.6f);
        snare(at(b, 1), g); snare(at(b, 3), g);
        for (int e = 0; e < 8; ++e) hat(at(b, e * 0.5), g);
    }
    void chord(int b, const int *notes, float g)
    {
        for (int i = 0; i < 3; ++i) tone(at(b, 0), bar(), notes[i], g * 0.07f, 4);
    }
    void bass(int b, int root, float g)
    {
        tone(at(b, 0), beat() * 1.5, root, g * 0.3f, 2);
        tone(at(b, 2), beat() * 1.5, root, g * 0.3f, 2);
    }
};

// A minor, harmonic: Am Dm E Am / F G Am Am
static const int AM[3] = {57, 60, 64}, DM[3] = {62, 65, 69}, E7[3] = {56, 59, 64}, FM[3] = {57, 60, 65}, GM[3] = {55, 59, 62};

static Synth song(double cents, double sr = 11025.0)
{
    Synth z(94.0, 0.7, 52, cents, sr);
    const int *verse[4] = {AM, DM, E7, AM}, *chorus[4] = {FM, GM, AM, AM};
    const int vroot[4] = {45, 38, 40, 45}, croot[4] = {41, 43, 45, 45};
    for (int b = 0; b < 8; ++b) z.drums(b, 1.0f);                                                       // intro: the break
    for (int b = 8; b < 24; ++b) { z.drums(b, 1.0f); z.chord(b, verse[b % 4], 1.0f); z.bass(b, vroot[b % 4], 1.0f); }
    for (int b = 24; b < 32; ++b) { z.chord(b, verse[b % 4], 1.4f); z.tone(z.at(b, 0), z.beat(), verse[b % 4][2] + 12, 0.08f, 3); }   // breakdown
    for (int b = 32; b < 48; ++b) { z.drums(b, 1.0f); z.chord(b, chorus[b % 4], 1.0f); z.bass(b, croot[b % 4], 1.0f); }
    for (int b = 48; b < 52; ++b) { const float g = 1.0f - (b - 47) * 0.22f; z.drums(b, g); z.chord(b, chorus[b % 4], g); }
    return z;
}

