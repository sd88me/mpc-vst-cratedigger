// See analysis.h.
#include "analysis.h"
#include "fft.h"
#include "listen.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <numeric>

namespace cd {
namespace {

const double PI = 3.14159265358979323846;

double percentile(std::vector<double> v, double p)
{
    if (v.empty()) return 0;
    std::sort(v.begin(), v.end());
    const double k = p * (double)(v.size() - 1);
    const size_t i = (size_t)k;
    return i + 1 < v.size() ? v[i] + (k - (double)i) * (v[i + 1] - v[i]) : v[i];
}

// Krumhansl-Kessler key profiles
const float KMAJ[12] = {6.35f, 2.23f, 3.48f, 2.33f, 4.38f, 4.09f, 2.52f, 5.19f, 2.39f, 3.66f, 2.29f, 2.88f};
const float KMIN[12] = {6.33f, 2.68f, 3.52f, 5.38f, 2.60f, 3.53f, 2.54f, 4.75f, 3.98f, 2.69f, 3.34f, 3.17f};

float pearson(const float *a, const float *b, int n)
{
    float ma = 0, mb = 0;
    for (int i = 0; i < n; ++i) { ma += a[i]; mb += b[i]; }
    ma /= (float)n; mb /= (float)n;
    float sab = 0, saa = 0, sbb = 0;
    for (int i = 0; i < n; ++i) { sab += (a[i] - ma) * (b[i] - mb); saa += (a[i] - ma) * (a[i] - ma); sbb += (b[i] - mb) * (b[i] - mb); }
    return saa > 0 && sbb > 0 ? sab / std::sqrt(saa * sbb) : 0.0f;
}

// best of the 24 keys for a chroma vector; conf = margin over the runner-up
int key_from_chroma(const float *c, float *conf)
{
    float sum = 0;
    for (int i = 0; i < 12; ++i) sum += c[i];
    if (sum <= 0) { if (conf) *conf = 0; return -1; }
    float best = -2, second = -2;
    int bk = -1;
    for (int k = 0; k < 24; ++k)
    {
        float prof[12];
        const float *base = k < 12 ? KMAJ : KMIN;
        for (int i = 0; i < 12; ++i) prof[(i + k % 12) % 12] = base[i];
        const float r = pearson(c, prof, 12);
        if (r > best) { second = best; best = r; bk = k; }
        else if (r > second) second = r;
    }
    if (conf) *conf = std::max(0.0f, std::min(1.0f, (best - second) * 5.0f));
    return bk;
}

struct Rng
{
    uint32_t s;
    explicit Rng(uint32_t seed) : s(seed ? seed * 2654435761u : 0x9e3779b9u) { next(); next(); }
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    double unit() { return (next() >> 8) * (1.0 / 16777216.0); }
};

// ---- bar features as one vector, for comparing stretches of the record ----------------------------------------------------------
const int FEAT = 12 + 6 + 2;
void bar_vec(const Bar &b, float *v)
{
    for (int i = 0; i < 12; ++i) v[i] = b.chroma[i];
    for (int i = 0; i < 6; ++i) v[12 + i] = b.bands[i] * 0.35f;
    v[18] = b.perc * 1.2f;
    v[19] = b.bass * 1.2f;
}
float vdist(const float *a, const float *b)
{
    float d = 0;
    for (int i = 0; i < FEAT; ++i) d += (a[i] - b[i]) * (a[i] - b[i]);
    return std::sqrt(d);
}

// a stretch of bars and how well it suits each role
struct Cand
{
    int bar, bars;
    float base;                    // loop quality
    float margin[NROLES];          // how well it fits each role, dB; above 0 it does
    float vec[FEAT];
};

// ---- the roles, from the level of each part ---------------------------------------------------------------------------------------
double todb(double e) { return 10.0 * std::log10(e + 1e-10); }
const double HEARD = -22.0;        // a part this far under the record's loud bars is not there

struct Usual { bool drums = false, bass = false; };   // heard in most of the record: something can break down
Usual usual_parts(const Analysis &a)
{
    int n = 0, d = 0, b = 0;
    for (const Bar &x : a.bars) if (x.valid) for (int h = 0; h < 2; ++h) { ++n; d += x.part[h][PART_DRUMS] > HEARD; b += x.part[h][PART_BASS] > HEARD; }
    Usual u;
    u.drums = n && d >= 0.6 * n;
    u.bass = n && b >= 0.6 * n;
    return u;
}

// the smallest distance (dB) to any of the role's conditions: above 0 all of them hold
float margin_of(const Analysis &a, const Usual &usual, int role, int bar, int bars)
{
    const int n = 2 * bars;
    std::vector<double> lv[NPARTS];
    double e[NPARTS] = {0, 0, 0, 0};
    for (int p = 0; p < NPARTS; ++p)
    {
        for (int i = 0; i < n; ++i) { const double v = a.bars[(size_t)(bar + i / 2)].part[i % 2][p]; lv[p].push_back(v); e[p] += std::pow(10.0, v / 10.0) / n; }
        std::sort(lv[p].begin(), lv[p].end());
    }
    const double D = todb(e[0]), B = todb(e[1]), O = todb(e[2]), V = todb(e[3]), all = todb(e[0] + e[1] + e[2] + e[3]);
    auto least = [&](int p, double share) { return lv[p][(size_t)((1.0 - share) * n)]; };             // the level it has in at least this share
    auto min_of = [](std::initializer_list<double> v) { return (float)std::min(v); };
    switch (role)
    {
    case ROLE_BREAK: return min_of({D - todb(e[1] + e[2] + e[3]) - 8.0, all + 16.0, lv[0].front() - HEARD});
    case ROLE_BASSLINE: return min_of({B - todb(e[2] + e[3]) - 2.0, all + 16.0, least(1, 0.75) - HEARD, -20.0 - least(3, 0.25)});
    case ROLE_MELODIC: return min_of({O - D - 3.0, O - V - 6.0, all + 20.0, least(2, 0.75) - HEARD});
    case ROLE_VOCAL: return min_of({V - todb(e[0] + e[1] + e[2]) + 5.0, least(3, 0.6) + 14.0});
    case ROLE_FULLMIX: return min_of({9.0 - (std::max({D, B, O}) - std::min({D, B, O})), all + 16.0, std::min({lv[0].front(), lv[1].front(), lv[2].front()}) - HEARD});
    case ROLE_BREAKDOWN:
    {   // the drums or the bass, there in most of the record, are out for the whole stretch; not a drum break, and something carries on
        const double out = std::max(usual.drums ? HEARD - least(0, 0.12) : -99.0, usual.bass ? HEARD - least(1, 0.12) : -99.0);
        return min_of({out, all + 20.0, 8.0 - (D - todb(e[1] + e[2] + e[3]))});
    }
    default: return 0.0f;
    }
}

std::vector<Cand> candidates(const Analysis &a, int L, const std::vector<std::vector<float>> &bv)
{
    std::vector<Cand> out;
    const int nb = (int)a.bars.size();
    if (L < 1 || nb < L) return out;
    std::vector<double> dbs;
    for (const Bar &b : a.bars) if (b.valid) dbs.push_back(b.db);
    if (dbs.empty()) return out;
    const double p90 = percentile(dbs, 0.9);
    const Usual usual = usual_parts(a);
    // bar to bar change (chord changes count) and section change: the four bars before against the four after, so a verse whose
    // chords change every bar is one section and the change into the breakdown stands out
    std::vector<float> nov((size_t)nb, 0.0f), sec((size_t)nb, 0.0f);
    float novmax = 1e-6f, secmax = 1e-6f;
    const int K = std::max(1, std::min(4, nb / 4));
    for (int i = 1; i < nb; ++i)
    {
        nov[(size_t)i] = vdist(bv[(size_t)i].data(), bv[(size_t)i - 1].data());
        novmax = std::max(novmax, nov[(size_t)i]);
        float m0[FEAT] = {}, m1[FEAT] = {};
        int n0 = 0, n1 = 0;
        for (int j = std::max(0, i - K); j < i; ++j, ++n0) for (int k = 0; k < FEAT; ++k) m0[k] += bv[(size_t)j][(size_t)k];
        for (int j = i; j < std::min(nb, i + K); ++j, ++n1) for (int k = 0; k < FEAT; ++k) m1[k] += bv[(size_t)j][(size_t)k];
        for (int k = 0; k < FEAT; ++k) { m0[k] /= (float)n0; m1[k] /= (float)n1; }
        // a level jump is a section change too (a fade, a drop)
        const float ddb = std::fabs(a.bars[(size_t)i].db - a.bars[(size_t)i - 1].db) / 12.0f;
        sec[(size_t)i] = vdist(m0, m1) + ddb;
        secmax = std::max(secmax, sec[(size_t)i]);
    }
    std::vector<int> bounds{0};   // section starts: local peaks of the section change
    for (int i = 1; i < nb; ++i)
        if (sec[(size_t)i] > 0.35f * secmax && sec[(size_t)i] >= sec[(size_t)i - 1] && (i + 1 >= nb || sec[(size_t)i] > sec[(size_t)i + 1]))
            bounds.push_back(i);
    for (int s = 0; s + L <= nb; ++s)
    {
        bool ok = true;
        double db = 0, inner = 0;
        Cand c;
        c.bar = s; c.bars = L;
        for (int i = 0; i < FEAT; ++i) c.vec[i] = 0;
        for (int i = s; i < s + L; ++i)
        {
            const Bar &b = a.bars[(size_t)i];
            if (!b.valid) { ok = false; break; }
            db += b.db;
            for (int k = 0; k < FEAT; ++k) c.vec[k] += bv[(size_t)i][(size_t)k] / (float)L;
            if (i > s) inner += vdist(bv[(size_t)i].data(), bv[(size_t)i - 1].data());
        }
        if (!ok) continue;
        db /= L;
        const float energy = (float)std::max(0.0, std::min(1.0, (db - (p90 - 15.0)) / 12.0));
        const float homog = L > 1 ? 1.0f - std::min(1.0f, (float)(inner / (L - 1)) / novmax) : 0.7f;
        // repeats: the bar after the stretch is like its first bar, so looping it sounds like the record going on
        float cont = 0.5f;
        if (s + L < nb && a.bars[(size_t)(s + L)].valid) cont = 1.0f - std::min(1.0f, vdist(bv[(size_t)s].data(), bv[(size_t)(s + L)].data()) / novmax);
        // phrases: start on a section start or a whole number of loops after one; never run across a section change
        int from = 0;
        float cross = 0;
        for (int b : bounds)
        {
            if (b <= s) from = b;
            else if (b < s + L) cross += 0.4f + 0.6f * sec[(size_t)b] / secmax;
        }
        const float phrase = (s - from) % L == 0 ? 0.4f : (L >= 4 && (s - from) % (L / 2) == 0) ? 0.15f : 0.0f;
        float edge = 0;
        if (s == 0 || s + L == nb) edge = 0.25f;   // fade ins and outs
        c.base = 1.0f * energy + 0.8f * cont + 0.3f * homog + phrase - cross - edge;
        for (int r = 0; r < NROLES; ++r) c.margin[r] = margin_of(a, usual, r, s, L);
        out.push_back(c);
    }
    return out;
}

bool overlaps(const Pad &p, int bar, int bars) { return bar < p.bar + p.bars && p.bar < bar + bars; }

float sim_penalty(const Cand &c, const std::vector<const float *> &picked)
{
    float m = 0;
    for (const float *v : picked) m = std::max(m, 1.0f / (1.0f + 3.0f * vdist(c.vec, v)));
    return m;
}

} // namespace

// ---- the analysis ---------------------------------------------------------------------------------------------------------------
Analysis analyze(const float *s, size_t n, double sr)
{
    Analysis a;
    a.sr = sr;
    a.duration = sr > 0 ? (double)n / sr : 0;
    if (s && n >= (size_t)ENV_COLS)
    {   // the waveform: the peak of each column's slice, scaled so a loud passage fills the display
        a.env.assign((size_t)ENV_COLS, 0.0f);
        for (int c = 0; c < ENV_COLS; ++c)
        {
            const size_t i0 = n * (size_t)c / ENV_COLS, i1 = std::max(i0 + 1, n * (size_t)(c + 1) / ENV_COLS);
            float pk = 0;
            for (size_t i = i0; i < i1 && i < n; ++i) pk = std::max(pk, std::fabs(s[i]));
            a.env[(size_t)c] = pk;
        }
        std::vector<float> sorted(a.env);
        std::sort(sorted.begin(), sorted.end());
        const float ref = std::max(1e-4f, sorted[(size_t)(sorted.size() * 0.97)]);
        for (float &v : a.env) v = std::min(1.0f, std::sqrt(v / ref));
    }
    if (!s || n < (size_t)(sr * 2)) return a;

    // 1. fine STFT: onset strength (spectral flux), its low band, and the energy in six bands
    const int N = 1024, H = 128;
    const double fps = sr / H;
    const int nbin = N / 2 + 1;
    const int lowbin = std::max(2, (int)(150.0 * N / sr));
    const double edges[7] = {0, 150, 400, 1000, 2000, 3500, sr / 2};
    int bandbin[7];
    for (int i = 0; i < 7; ++i) bandbin[i] = std::min(nbin, (int)(edges[i] * N / sr));
    const long nfr = (long)(n / H) + 1;
    std::vector<float> onset((size_t)nfr, 0.0f), lowflux((size_t)nfr, 0.0f);
    const int DEC = 4;           // the bands are only summed per bar: every 4th frame (46 ms at 11 kHz)
    const long nfr2 = (nfr + DEC - 1) / DEC;
    std::vector<float> fband((size_t)nfr2 * 6, 0.0f);
    {
        Fft f(N);
        std::vector<cpx> buf((size_t)N);
        std::vector<float> m((size_t)nbin), m2((size_t)nbin), prev((size_t)nbin, 0.0f), lg((size_t)nbin);
        for (long t = 0; t < nfr; ++t)
        {
            if (t % 2 == 0) f.mag2(s, n, t * H - N / 2, (t + 1) * H - N / 2, buf, m.data(), m2.data());
            else m.swap(m2);
            float flux = 0, lf = 0;
            for (int k = 0; k < nbin; ++k)
            {
                lg[(size_t)k] = std::log1p(100.0f * m[(size_t)k]);
                const float d = lg[(size_t)k] - prev[(size_t)k];
                if (d > 0) { flux += d; if (k <= lowbin) lf += d; }
            }
            prev.swap(lg);
            onset[(size_t)t] = flux;
            lowflux[(size_t)t] = lf;
            if (t % DEC == 0)
            {
                const long t2 = t / DEC;
                for (int b = 0; b < 6; ++b)
                {
                    float e = 0;
                    for (int k = bandbin[b]; k < bandbin[b + 1]; ++k) e += m[(size_t)k] * m[(size_t)k];
                    fband[(size_t)t2 * 6 + (size_t)b] = e;
                }
            }
        }
    }

    // 2. tempo: autocorrelation of the onset strength with a log-normal preference around 110 bpm
    std::vector<float> o((size_t)nfr);
    {
        const int w = (int)fps;   // remove a 1 s moving average
        double acc = 0;
        std::vector<float> mavg((size_t)nfr);
        for (long t = 0; t < nfr; ++t)
        {
            acc += onset[(size_t)t];
            if (t >= w) acc -= onset[(size_t)(t - w)];
            mavg[(size_t)t] = (float)(acc / std::min<long>(t + 1, w));
        }
        for (long t = 0; t < nfr; ++t)
        {
            const long c = std::min(nfr - 1, t + w / 2);
            o[(size_t)t] = std::max(0.0f, onset[(size_t)t] - mavg[(size_t)c]);
        }
    }
    const int lmin = (int)std::floor(fps * 60.0 / 200.0), lmax = (int)std::ceil(fps * 60.0 / 55.0);
    std::vector<double> ac((size_t)lmax * 4 + 8, 0.0);
    for (int L = lmin - 1; L <= lmax * 4 + 4 && L < nfr; ++L)
    {
        double sum = 0;
        for (long t = L; t < nfr; ++t) sum += (double)o[(size_t)t] * o[(size_t)(t - L)];
        ac[(size_t)L] = sum / (double)(nfr - L);
    }
    double bestv = -1, acmean = 0;
    int bestL = (int)(fps * 60.0 / 110.0);
    for (int L = lmin; L <= lmax; ++L)
    {
        const double bpm = 60.0 * fps / L;
        const double z = std::log2(bpm / 110.0) / 0.75;
        // the pulse has to hold two and four beats on too (a little either side: the period is not a whole number of frames), or a
        // dotted accent (three sixteenths) passes for the beat
        auto on = [&](int k) { double m = 0; for (int d = -(k / 2); d <= k / 2; ++d) m = std::max(m, ac[(size_t)(k * L + d)]); return m; };
        const double v = (ac[(size_t)L] + 0.5 * on(2) + on(4)) * std::exp(-0.5 * z * z);
        acmean += ac[(size_t)L];
        if (v > bestv) { bestv = v; bestL = L; }
    }
    acmean /= (lmax - lmin + 1);
    double period = bestL;
    {   // parabolic peak
        const double y0 = ac[(size_t)bestL - 1], y1 = ac[(size_t)bestL], y2 = ac[(size_t)bestL + 1], den = y0 - 2 * y1 + y2;
        if (den < 0) period += std::max(-0.5, std::min(0.5, 0.5 * (y0 - y2) / den));
    }
    a.bpm_conf = acmean > 0 ? (float)std::max(0.0, std::min(1.0, (ac[(size_t)bestL] / acmean - 1.0) / 3.0)) : 0.0f;

    // 3. beats: dynamic programming (Ellis 2007), onset strength smoothed and normalised
    std::vector<double> beatf;
    {
        double m = 0, sd = 0;
        for (float v : o) m += v;
        m /= (double)nfr;
        for (float v : o) sd += (v - m) * (v - m);
        sd = std::sqrt(sd / (double)nfr) + 1e-9;
        std::vector<double> ls((size_t)nfr, 0.0);
        const int gw = std::max(1, (int)(period / 32.0));
        for (long t = 0; t < nfr; ++t)
        {
            double acc = 0;
            for (int k = -2 * gw; k <= 2 * gw; ++k)
            {
                const long j = t + k;
                if (j >= 0 && j < nfr) acc += o[(size_t)j] / sd * std::exp(-0.5 * (double)k * k / ((double)gw * gw));
            }
            ls[(size_t)t] = acc;
        }
        std::vector<double> cum((size_t)nfr, 0.0);
        std::vector<long> back((size_t)nfr, -1);
        const double tight = 100.0;
        for (long t = 0; t < nfr; ++t)
        {
            double best = 0;   // starting fresh is always allowed
            long arg = -1;
            for (long tau = t - (long)std::round(2 * period); tau <= t - (long)std::round(period / 2); ++tau)
            {
                if (tau < 0) continue;
                const double lr = std::log((double)(t - tau) / period);
                const double v = cum[(size_t)tau] - tight * lr * lr;
                if (arg < 0 || v > best) { best = v; arg = tau; }
            }
            cum[(size_t)t] = ls[(size_t)t] + best;
            back[(size_t)t] = arg;
        }
        long end = nfr - 1;
        for (long t = std::max<long>(0, nfr - 1 - (long)std::round(period)); t < nfr; ++t) if (cum[(size_t)t] > cum[(size_t)end]) end = t;
        for (long t = end; t >= 0; t = back[(size_t)t]) beatf.push_back((double)t);
        std::reverse(beatf.begin(), beatf.end());
        // trim weak beats at both ends (silence, fade ins)
        double lsm = 0;
        for (double b : beatf) lsm += ls[(size_t)b];
        lsm = beatf.empty() ? 0 : lsm / (double)beatf.size();
        while (beatf.size() > 2 && ls[(size_t)beatf.front()] < 0.2 * lsm) beatf.erase(beatf.begin());
        while (beatf.size() > 2 && ls[(size_t)beatf.back()] < 0.2 * lsm) beatf.pop_back();
    }
    for (double b : beatf) a.beats.push_back(b * H / sr);
    if (a.beats.size() >= 8)
    {   // tempo: least squares over the grid
        const double k = (double)a.beats.size();
        double sx = 0, sy = 0, sxx = 0, sxy = 0;
        for (size_t i = 0; i < a.beats.size(); ++i) { sx += (double)i; sy += a.beats[i]; sxx += (double)i * i; sxy += (double)i * a.beats[i]; }
        const double slope = (k * sxy - sx * sy) / (k * sxx - sx * sx);
        a.bpm = slope > 0 ? 60.0 / slope : 60.0 * fps / period;
    }
    else a.bpm = 60.0 * fps / period;

    // 4. tonal STFT: tuning, then chroma per frame
    const int NB = sr > 16000 ? 8192 : 4096, HB = NB / 4;
    const long nfb = (long)(n / HB) + 1;
    std::vector<float> chroma((size_t)nfb * 12, 0.0f), cweight((size_t)nfb, 0.0f);
    {
        Fft f(NB);
        std::vector<cpx> buf((size_t)NB);
        const int nb2 = NB / 2 + 1;
        std::vector<float> m((size_t)nb2), m2((size_t)nb2);
        const int k0 = std::max(1, (int)(80.0 * NB / sr)), k1 = std::min(nb2 - 2, (int)(2000.0 * NB / sr));
        double cs = 0, sn = 0;
        std::vector<std::vector<float>> keep;   // magnitude spectra between k0 and k1, kept for the second pass
        keep.reserve((size_t)nfb);
        for (long t = 0; t < nfb; ++t)
        {
            if (t % 2 == 0) f.mag2(s, n, t * HB - NB / 2, (t + 1) * HB - NB / 2, buf, m.data(), m2.data());
            else m.swap(m2);
            keep.emplace_back(m.begin() + k0, m.begin() + k1 + 1);
            float mx = 0;
            for (int k = k0; k <= k1; ++k) mx = std::max(mx, m[(size_t)k]);
            if (mx <= 0) continue;
            for (int k = k0 + 1; k < k1; ++k)
            {
                const float y0 = m[(size_t)k - 1], y1 = m[(size_t)k], y2 = m[(size_t)k + 1];
                if (y1 < 0.1f * mx || y1 < y0 || y1 < y2) continue;
                const float den = y0 - 2 * y1 + y2;
                const double kk = k + (den < 0 ? 0.5 * (y0 - y2) / den : 0.0);
                const double midi = 69.0 + 12.0 * std::log2(kk * sr / NB / 440.0);
                const double dev = midi - std::round(midi);
                cs += y1 * std::cos(2 * PI * dev);
                sn += y1 * std::sin(2 * PI * dev);
            }
        }
        const double tune = (cs != 0 || sn != 0) ? std::atan2(sn, cs) / (2 * PI) : 0.0;   // semitones, -0.5..0.5
        a.tuning_cents = (float)(tune * 100.0);
        for (long t = 0; t < nfb; ++t)
        {
            float *c = &chroma[(size_t)t * 12];
            const std::vector<float> &mm = keep[(size_t)t];
            float tot = 0;
            for (int k = k0; k <= k1; ++k)
            {
                const float v = mm[(size_t)(k - k0)];
                if (v <= 0) continue;
                const double midi = 69.0 + 12.0 * std::log2((double)k * sr / NB / 440.0) - tune;
                const double r = std::round(midi), d = std::fabs(midi - r);
                if (d > 0.4) continue;
                const float w = (float)std::cos(PI * d / 0.8);   // 1 on the note, ~0 a fifth of a tone away
                const int pc = (((int)r % 12) + 12) % 12;
                c[pc] += v * w * w;
                tot += v * w * w;
            }
            if (tot > 0) for (int i = 0; i < 12; ++i) c[i] /= tot;
            cweight[(size_t)t] = std::sqrt(tot);
        }
    }

    // 5. downbeat: the beat phase (of 4) with the most low-band attack and harmony change
    if (a.beats.size() >= 8)
    {
        auto lowat = [&](double sec) {
            const long t = (long)std::round(sec * fps);
            float v = 0;
            for (long j = t - 2; j <= t + 2; ++j) if (j >= 0 && j < nfr) v = std::max(v, lowflux[(size_t)j]);
            return v;
        };
        auto chroma_mean = [&](double t0, double t1, float *out) {
            for (int i = 0; i < 12; ++i) out[i] = 0;
            long f0 = std::max(0L, (long)(t0 * sr / HB)), f1 = std::min(nfb - 1, (long)(t1 * sr / HB));
            for (long t = f0; t <= f1; ++t) for (int i = 0; i < 12; ++i) out[i] += chroma[(size_t)t * 12 + (size_t)i] * cweight[(size_t)t];
        };
        double lmax_ = 1e-9;
        for (double b : a.beats) lmax_ = std::max(lmax_, (double)lowat(b));
        double score[4] = {0, 0, 0, 0};
        for (size_t i = 1; i + 1 < a.beats.size(); ++i)
        {
            float c0[12], c1[12];
            chroma_mean(a.beats[i - 1], a.beats[i], c0);
            chroma_mean(a.beats[i], a.beats[i + 1], c1);
            score[i % 4] += lowat(a.beats[i]) / lmax_ + 0.5 * (1.0 - std::max(0.0f, pearson(c0, c1, 12)));
        }
        score[0] += lowat(a.beats[0]) / lmax_;
        int best = 0;
        for (int p = 1; p < 4; ++p) if (score[p] > score[best]) best = p;
        a.downbeat = best;
    }

    // 6. bars and their features
    std::vector<double> rmsdb;
    for (size_t i = (size_t)a.downbeat; i + 4 < a.beats.size(); i += 4)
    {
        Bar b;
        b.start = a.beats[i];
        b.end = a.beats[i + 4];
        const size_t s0 = (size_t)std::max(0.0, b.start * sr), s1 = std::min(n, (size_t)(b.end * sr));
        double e = 0;
        for (size_t k = s0; k < s1; ++k) e += (double)s[k] * s[k];
        b.db = s1 > s0 && e > 0 ? (float)(10.0 * std::log10(e / (double)(s1 - s0))) : -120.0f;
        const long f0 = (long)(b.start * fps / DEC), f1 = std::min(nfr2, (long)(b.end * fps / DEC));
        double band[6] = {0, 0, 0, 0, 0, 0}, on = 0;
        for (long t = f0; t < f1; ++t) for (int k = 0; k < 6; ++k) band[k] += fband[(size_t)t * 6 + (size_t)k];
        const long o0 = (long)(b.start * fps), o1 = std::min(nfr, (long)(b.end * fps));
        for (long t = o0; t < o1; ++t) on += onset[(size_t)t];
        b.onset = o1 > o0 ? (float)(on / (double)(o1 - o0)) : 0.0f;
        double btot = 0;
        for (double v : band) btot += v;
        b.bass = btot > 0 ? (float)(band[0] / btot) : 0.0f;
        double lmean = 0;
        for (int k = 0; k < 6; ++k) { b.bands[k] = (float)std::log10(band[k] + 1e-9); lmean += b.bands[k]; }
        for (int k = 0; k < 6; ++k) b.bands[k] -= (float)(lmean / 6.0);
        const long c0 = std::max(0L, (long)(b.start * sr / HB)), c1 = std::min(nfb - 1, (long)(b.end * sr / HB));
        float c[12] = {};
        for (long t = c0; t <= c1; ++t) for (int k = 0; k < 12; ++k) c[k] += chroma[(size_t)t * 12 + (size_t)k] * cweight[(size_t)t];
        float l2 = 0, mx = 0, sum = 0;
        for (int k = 0; k < 12; ++k) { l2 += c[k] * c[k]; mx = std::max(mx, c[k]); sum += c[k]; }
        l2 = std::sqrt(l2);
        for (int k = 0; k < 12; ++k) b.chroma[k] = l2 > 0 ? c[k] / l2 : 0.0f;
        // peakiness: a few strong pitch classes (a chord) against a flat spread (noise, drums); weighed below by how much is not drums
        const float flat = sum > 0 ? (mx - sum / 12.0f) / mx : 0.0f;
        b.tonal = flat;
        a.bars.push_back(b);
        rmsdb.push_back(b.db);
    }
    {   // what plays in each half bar, against the loud bars
        const Parts parts = listen(s, n, sr);
        std::vector<double> tot;
        for (Bar &b : a.bars)
        {
            double drums = 0, all = 0;
            for (int h = 0; h < 2; ++h)
            {
                const double m = 0.5 * (b.start + b.end);
                double e = 0;
                for (int p = 0; p < NPARTS; ++p) { b.part[h][p] = parts.level((Part)p, h ? m : b.start, h ? b.end : m); e += std::pow(10.0, b.part[h][p] / 10.0); }
                tot.push_back(todb(e));
                drums += std::pow(10.0, b.part[h][PART_DRUMS] / 10.0);
                all += e;
            }
            b.perc = all > 0 ? (float)(drums / all) : 0.0f;
            b.tonal *= 1.0f - b.perc;
        }
        const float ref = (float)percentile(tot, 0.9);
        for (Bar &b : a.bars) for (int h = 0; h < 2; ++h) for (int p = 0; p < NPARTS; ++p) b.part[h][p] -= ref;
    }
    if (!rmsdb.empty())
    {
        const double p90 = percentile(rmsdb, 0.9);
        for (Bar &b : a.bars) b.valid = b.db > p90 - 24.0 && b.db > -60.0;
    }

    // 7. key: the chroma of the whole record, harmonic frames weighed by level
    {
        float c[12] = {};
        for (long t = 0; t < nfb; ++t) for (int k = 0; k < 12; ++k) c[k] += chroma[(size_t)t * 12 + (size_t)k] * cweight[(size_t)t];
        a.key = key_from_chroma(c, &a.key_conf);
    }
    return a;
}

int key_of_bars(const Analysis &a, int bar, int nbars, float *conf)
{
    float c[12] = {}, tonal = 0;
    int cnt = 0;
    for (int i = std::max(0, bar); i < std::min((int)a.bars.size(), bar + nbars); ++i, ++cnt)
    {
        for (int k = 0; k < 12; ++k) c[k] += a.bars[(size_t)i].chroma[k] * std::pow(10.0f, a.bars[(size_t)i].db / 40.0f);
        tonal += a.bars[(size_t)i].tonal;
    }
    if (cnt == 0 || tonal / (float)cnt < 0.2f) { if (conf) *conf = 0; return -1; }   // drums: no key to speak of
    return key_from_chroma(c, conf);
}

std::string key_name(int key)
{
    static const char *const MAJ[12] = {"C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
    static const char *const MIN[12] = {"Cm", "C#m", "Dm", "Ebm", "Em", "Fm", "F#m", "Gm", "G#m", "Am", "Bbm", "Bm"};
    if (key < 0 || key >= 24) return "";
    return key < 12 ? MAJ[key] : MIN[key - 12];
}

const char *role_name(int role)
{
    switch (role)
    {
    case ROLE_MELODIC: return "MELODIC";
    case ROLE_FULLMIX: return "FULL MIX";
    case ROLE_BREAK: return "BREAK";
    case ROLE_WILD: return "WILD";
    case ROLE_BREAKDOWN: return "BREAKDOWN";
    case ROLE_BASSLINE: return "BASSLINE";
    case ROLE_VOCAL: return "VOCAL";
    default: return "LOOP";
    }
}

// ---- pads -----------------------------------------------------------------------------------------------------------------------
namespace {

std::vector<std::vector<float>> bar_vectors(const Analysis &a)
{
    std::vector<std::vector<float>> bv(a.bars.size(), std::vector<float>((size_t)FEAT));
    for (size_t i = 0; i < a.bars.size(); ++i) bar_vec(a.bars[i], bv[i].data());
    return bv;
}

// what a stretch is worth in a role: how clearly it is one (more than 8 dB inside is as clear as it gets), then how well it loops
float worth(const Cand &c, int role)
{
    if (role == ROLE_LOOP || role == ROLE_WILD) return c.base;
    return 0.35f * std::min(8.0f, c.margin[role]) + 0.5f * c.base;
}

// the most fitting candidate for a role, minus similarity to what is picked; no overlap with `taken` unless nothing else fits.
// Null when no stretch is one (never for a LOOP).
const Cand *choose(const std::vector<Cand> &cs, const std::vector<Pad> &taken, const std::vector<const float *> &vecs,
                   int role, float simw, Rng *rng, int topk, int exclude_bar)
{
    for (int pass = 0; pass < (role == ROLE_LOOP || role == ROLE_WILD ? 3 : 2); ++pass)
    {
        std::vector<std::pair<float, const Cand *>> ranked;
        for (const Cand &c : cs)
        {
            if (c.bar == exclude_bar || c.margin[role] < 0) continue;
            bool clash = false;
            for (const Pad &p : taken)
            {
                if (pass == 0 && overlaps(p, c.bar, c.bars)) clash = true;
                if (pass == 1 && p.bar == c.bar) clash = true;   // overlap allowed, the same start is not
            }
            if (clash) continue;
            ranked.push_back({worth(c, role) - simw * sim_penalty(c, vecs), &c});
        }
        if (ranked.empty()) continue;
        std::sort(ranked.begin(), ranked.end(), [](const std::pair<float, const Cand *> &x, const std::pair<float, const Cand *> &y) {
            return x.first > y.first || (x.first == y.first && x.second->bar < y.second->bar);
        });
        if (!rng || topk <= 1) return ranked.front().second;
        const int k = std::max(1, std::min(topk, ((int)ranked.size() + 2) / 3));   // among the best third at most
        return ranked[(size_t)(rng->next() % (uint32_t)k)].second;
    }
    return nullptr;
}

Pad make_pad(const Analysis &a, const Cand &c, int role)
{
    Pad p;
    p.role = role;
    p.bar = c.bar;
    p.bars = c.bars;
    p.start = a.bars[(size_t)c.bar].start;
    p.end = a.bars[(size_t)(c.bar + c.bars - 1)].end;
    p.key = key_of_bars(a, c.bar, c.bars);
    p.score = c.base;
    return p;
}

int clamp_bars(const Analysis &a, int L) { return std::max(1, std::min(L, (int)a.bars.size())); }

} // namespace

std::vector<Pad> pick_pads(const Analysis &a, const PadOptions &o)
{
    std::vector<Pad> pads;
    if (a.bars.empty()) return pads;
    const auto bv = bar_vectors(a);
    const int LL = clamp_bars(a, o.loop_bars), LB = clamp_bars(a, o.break_bars);
    std::vector<Cand> loops = candidates(a, LL, bv), brks = candidates(a, LB, bv);
    if (loops.empty())
    {   // a record with no stretch loud enough everywhere: allow every bar
        Analysis b = a;
        for (Bar &x : b.bars) x.valid = true;
        loops = candidates(b, LL, bv);
        if (brks.empty()) brks = candidates(b, LB, bv);
    }
    static const int LAYOUT[8] = {ROLE_BREAK, ROLE_BREAKDOWN, ROLE_BASSLINE, ROLE_MELODIC, ROLE_VOCAL, ROLE_FULLMIX, ROLE_LOOP, ROLE_LOOP};
    // the rarest first, so that a common one does not take its bars
    static const int ORDER[6] = {0, 2, 1, 4, 3, 5};
    pads.resize(8);
    std::vector<Pad> taken;
    std::vector<const float *> vecs;
    bool have[8] = {};
    auto take = [&](int k, const Cand *c, int role) {
        if (!c) return;
        pads[(size_t)k] = make_pad(a, *c, role);
        have[k] = true;
        taken.push_back(pads[(size_t)k]);
        vecs.push_back(c->vec);
    };
    for (int k : ORDER) take(k, choose(LAYOUT[k] == ROLE_BREAK ? brks : loops, taken, vecs, LAYOUT[k], 0.3f, nullptr, 1, -1), LAYOUT[k]);
    // everything else is a loop, as different from the others as can be; a short record repeats itself
    for (int k = 7; k >= 0; --k)
        if (!have[k]) take(k, choose(loops, taken, vecs, ROLE_LOOP, 0.8f, nullptr, 1, -1), ROLE_LOOP);
    for (int k = 0; k < 8; ++k)
        if (!have[k]) { if (taken.empty()) return std::vector<Pad>(); pads[(size_t)k] = taken[(size_t)k % taken.size()]; }
    return pads;
}

float role_margin(const Analysis &a, int role, int bar, int bars)
{
    if (bar < 0 || bars < 1 || bar + bars > (int)a.bars.size() || role < 0 || role >= NROLES) return -99.0f;
    return margin_of(a, usual_parts(a), role, bar, bars);
}

bool reroll_pad(const Analysis &a, std::vector<Pad> &pads, int idx, uint32_t seed, int bars)
{
    if (idx < 0 || idx >= (int)pads.size() || a.bars.empty()) return false;
    const auto bv = bar_vectors(a);
    const int role = pads[(size_t)idx].role;
    const int L = clamp_bars(a, bars > 0 ? bars : pads[(size_t)idx].bars);
    std::vector<Cand> cs = candidates(a, L, bv);
    if (cs.empty()) return false;
    std::vector<Pad> others;
    std::vector<const float *> vecs;
    for (size_t i = 0; i < pads.size(); ++i) if ((int)i != idx) others.push_back(pads[i]);
    Rng rng(seed);
    int got = role;
    const Cand *c = choose(cs, others, vecs, role, 0.0f, &rng, role == ROLE_WILD ? 1000 : 5, pads[(size_t)idx].bar);
    if (!c)
    {   // the record has no other: a loop
        got = ROLE_LOOP;
        c = choose(cs, others, vecs, got, 0.0f, &rng, 5, pads[(size_t)idx].bar);
    }
    if (!c) return false;
    const int mod = got == ROLE_WILD ? (int)(rng.next() % 3) : MOD_NONE;
    pads[(size_t)idx] = make_pad(a, *c, got);
    pads[(size_t)idx].mod = mod;
    return true;
}

double snap_onset(const float *s, size_t n, double sr, double t, double win)
{
    if (!s || n == 0 || sr <= 0) return t;
    // energy just after each point against just before it, in 6 ms windows (longer than half a cycle of a kick, so its wobble does
    // not count), stepped every 0.5 ms; the attack is where that ratio peaks
    const int w = std::max(8, (int)(sr * 0.006)), step = std::max(1, (int)(sr * 0.0005));
    const long c = (long)(t * sr), lo = std::max((long)w, c - (long)(win * sr)), hi = std::min((long)n - w, c + (long)(win * sr));
    if (hi <= lo + step) return t;
    auto energy = [&](long at) { double e = 0; for (long k = at; k < at + w; ++k) e += (double)s[k] * s[k]; return e; };
    double emax = 0;
    for (long k = lo; k < hi; k += step) emax = std::max(emax, energy(k));
    if (emax <= 0) return t;
    const double floor = 0.01 * emax;
    double best = 0;
    long arg = -1;
    for (long k = lo; k < hi; k += step)
    {
        const double r = (energy(k) + floor) / (energy(k - w) + floor);
        if (r > best) { best = r; arg = k; }
    }
    if (arg < 0 || best < 4.0) return t;   // no clear attack (a pad, a swell): keep the grid
    return (double)arg / sr;
}

} // namespace cd
