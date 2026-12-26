// See analysis.h.
#include "analysis.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <numeric>

namespace cd {
namespace {

const double PI = 3.14159265358979323846;
typedef std::complex<float> cpx;

// ---- radix-2 FFT ---------------------------------------------------------------------------------------------------------------
struct Fft
{
    int n;
    std::vector<cpx> tw;
    std::vector<int> rev;
    std::vector<float> win;   // Hann
    explicit Fft(int n_) : n(n_), tw((size_t)n_ / 2), rev((size_t)n_), win((size_t)n_)
    {
        for (int i = 0; i < n / 2; ++i) tw[(size_t)i] = std::polar(1.0f, (float)(-2.0 * PI * i / n));
        int bits = 0;
        while ((1 << bits) < n) ++bits;
        for (int i = 0; i < n; ++i)
        {
            int r = 0;
            for (int b = 0; b < bits; ++b) if (i & (1 << b)) r |= 1 << (bits - 1 - b);
            rev[(size_t)i] = r;
        }
        for (int i = 0; i < n; ++i) win[(size_t)i] = (float)(0.5 - 0.5 * std::cos(2.0 * PI * i / n));
    }
    void run(std::vector<cpx> &x) const
    {
        for (int i = 0; i < n; ++i) if (i < rev[(size_t)i]) std::swap(x[(size_t)i], x[(size_t)rev[(size_t)i]]);
        for (int len = 2; len <= n; len <<= 1)
        {
            const int step = n / len, half = len / 2;
            for (int i = 0; i < n; i += len)
                for (int j = 0; j < half; ++j)
                {
                    // written out: std::complex's operator* checks for NaN and infinity through a library call
                    const cpx u = x[(size_t)(i + j)], y = x[(size_t)(i + j + half)], w = tw[(size_t)(j * step)];
                    const cpx v(y.real() * w.real() - y.imag() * w.imag(), y.real() * w.imag() + y.imag() * w.real());
                    x[(size_t)(i + j)] = u + v;
                    x[(size_t)(i + j + half)] = u - v;
                }
        }
    }
    // magnitudes (n/2+1) of the windowed frame starting at sample `at` (zero outside the buffer)
    void mag(const float *s, size_t len, long at, std::vector<cpx> &buf, std::vector<float> &out) const
    {
        for (int i = 0; i < n; ++i)
        {
            const long k = at + i;
            buf[(size_t)i] = cpx(k >= 0 && (size_t)k < len ? s[k] * win[(size_t)i] : 0.0f, 0.0f);
        }
        run(buf);
        for (int i = 0; i <= n / 2; ++i)
        {
            const float re = buf[(size_t)i].real(), im = buf[(size_t)i].imag();
            out[(size_t)i] = std::sqrt(re * re + im * im);
        }
    }
};

float median_of(float *v, int n)
{
    std::nth_element(v, v + n / 2, v + n);
    return v[n / 2];
}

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
    float fullness, melodic, brk;  // role fitness, 0..1
    float vec[FEAT];
};

std::vector<Cand> candidates(const Analysis &a, int L, const std::vector<std::vector<float>> &bv)
{
    std::vector<Cand> out;
    const int nb = (int)a.bars.size();
    if (L < 1 || nb < L) return out;
    std::vector<double> dbs, percs, tonals, basses;
    for (const Bar &b : a.bars) if (b.valid) { dbs.push_back(b.db); percs.push_back(b.perc); tonals.push_back(b.tonal); basses.push_back(b.bass); }
    if (dbs.empty()) return out;
    const double p90 = percentile(dbs, 0.9);
    auto rank = [](const std::vector<double> &v, double x) {   // percentile of x in v, 0..1
        if (v.size() < 2) return 0.5f;
        size_t below = 0;
        for (double y : v) if (y < x) ++below;
        return (float)below / (float)(v.size() - 1);
    };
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
        double db = 0, perc = 0, tonal = 0, bass = 0, inner = 0;
        Cand c;
        c.bar = s; c.bars = L;
        for (int i = 0; i < FEAT; ++i) c.vec[i] = 0;
        for (int i = s; i < s + L; ++i)
        {
            const Bar &b = a.bars[(size_t)i];
            if (!b.valid) { ok = false; break; }
            db += b.db; perc += b.perc; tonal += b.tonal; bass += b.bass;
            for (int k = 0; k < FEAT; ++k) c.vec[k] += bv[(size_t)i][(size_t)k] / (float)L;
            if (i > s) inner += vdist(bv[(size_t)i].data(), bv[(size_t)i - 1].data());
        }
        if (!ok) continue;
        db /= L; perc /= L; tonal /= L; bass /= L;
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
        const float rp = rank(percs, perc), rt = rank(tonals, tonal), rb = rank(basses, bass);
        c.fullness = std::min(rp, std::min(rt, rb)) * energy;
        c.melodic = (1.0f - rp) * (0.4f + 0.6f * rt) * (0.3f + 0.7f * energy) * (float)std::min(1.0, tonal * 3.0);
        // a break is drums standing out of the music around them: bare of bass and chords, and more percussive than the bars either side
        double around = 0;
        int na = 0;
        for (int i = std::max(0, s - 4); i < std::min(nb, s + L + 4); ++i)
            if ((i < s || i >= s + L) && a.bars[(size_t)i].valid) { around += a.bars[(size_t)i].perc; ++na; }
        const float contrast = na ? (float)std::max(0.0, std::min(1.0, (perc - around / na) / 0.25)) : 0.0f;
        c.brk = rp * (1.0f - 0.7f * rt) * (1.0f - 0.4f * rb) * (0.3f + 0.7f * energy) * (float)std::min(1.0, perc * 1.6) * (0.7f + 0.6f * contrast);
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

    // 1. fine STFT: onset strength (spectral flux), its low band, and every other frame a harmonic/percussive split
    const int N = 1024, H = 128;
    const double fps = sr / H;
    const int nbin = N / 2 + 1;
    const int lowbin = std::max(2, (int)(150.0 * N / sr));
    const double edges[7] = {0, 150, 400, 1000, 2000, 3500, sr / 2};
    int bandbin[7];
    for (int i = 0; i < 7; ++i) bandbin[i] = std::min(nbin, (int)(edges[i] * N / sr));
    const int hpbin = std::min(nbin, (int)(3500.0 * N / sr));
    const long nfr = (long)(n / H) + 1;
    std::vector<float> onset((size_t)nfr, 0.0f), lowflux((size_t)nfr, 0.0f);
    // the split is only summed per bar: every 4th frame (46 ms at 11 kHz), medians over 9 frames (0.4 s) and 9 bins (100 Hz), up to 3.5 kHz
    const int MT = 9, MF = 9, DEC = 4;
    const long nfr2 = (nfr + DEC - 1) / DEC;
    std::vector<float> fperc((size_t)nfr2, 0.0f), fharm((size_t)nfr2, 0.0f);
    std::vector<float> fband((size_t)nfr2 * 6, 0.0f);
    {
        Fft f(N);
        std::vector<cpx> buf((size_t)N);
        std::vector<float> m((size_t)nbin), prev((size_t)nbin, 0.0f), lg((size_t)nbin);
        std::vector<std::vector<float>> ring((size_t)MT, std::vector<float>((size_t)nbin, 0.0f));   // power spectra, hop DEC*H
        std::vector<float> tmp((size_t)std::max(MT, MF));
        long pushed = 0;
        auto split = [&](long c) {   // the frame (hop DEC*H) in the middle of the ring
            const std::vector<float> &S = ring[(size_t)(c % MT)];
            float pe = 0, he = 0;
            for (int k = 0; k < hpbin; ++k)
            {
                for (int t = 0; t < MT; ++t) tmp[(size_t)t] = ring[(size_t)t][(size_t)k];
                const float h = median_of(tmp.data(), MT);
                int cnt = 0;
                for (int j = k - MF / 2; j <= k + MF / 2; ++j) tmp[(size_t)cnt++] = j >= 0 && j < hpbin ? S[(size_t)j] : 0.0f;
                const float p = median_of(tmp.data(), cnt);
                const float den = h * h + p * p;
                if (den <= 0) continue;
                pe += S[(size_t)k] * p * p / den;
                he += S[(size_t)k] * h * h / den;
            }
            fperc[(size_t)c] = pe;
            fharm[(size_t)c] = he;
        };
        for (long t = 0; t < nfr; ++t)
        {
            f.mag(s, n, t * H - N / 2, buf, m);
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
                std::vector<float> &S = ring[(size_t)(t2 % MT)];
                for (int k = 0; k < nbin; ++k) S[(size_t)k] = m[(size_t)k] * m[(size_t)k];
                for (int b = 0; b < 6; ++b)
                {
                    float e = 0;
                    for (int k = bandbin[b]; k < bandbin[b + 1]; ++k) e += S[(size_t)k];
                    fband[(size_t)t2 * 6 + (size_t)b] = e;
                }
                pushed = t2 + 1;
                if (t2 >= MT / 2) split(t2 - MT / 2);
            }
        }
        // the last half ring: pad with silence
        for (long t2 = pushed; t2 < pushed + MT / 2; ++t2)
        {
            std::fill(ring[(size_t)(t2 % MT)].begin(), ring[(size_t)(t2 % MT)].end(), 0.0f);
            if (t2 - MT / 2 >= 0 && t2 - MT / 2 < nfr2) split(t2 - MT / 2);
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
    std::vector<double> ac((size_t)lmax + 2, 0.0);
    for (int L = lmin - 1; L <= lmax + 1 && L < nfr; ++L)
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
        const double v = ac[(size_t)L] * std::exp(-0.5 * z * z);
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
        std::vector<float> m((size_t)nb2);
        const int k0 = std::max(1, (int)(80.0 * NB / sr)), k1 = std::min(nb2 - 2, (int)(2000.0 * NB / sr));
        double cs = 0, sn = 0;
        std::vector<std::vector<float>> keep;   // magnitude spectra between k0 and k1, kept for the second pass
        keep.reserve((size_t)nfb);
        for (long t = 0; t < nfb; ++t)
        {
            f.mag(s, n, t * HB - NB / 2, buf, m);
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
        double pe = 0, he = 0, band[6] = {0, 0, 0, 0, 0, 0}, on = 0;
        for (long t = f0; t < f1; ++t)
        {
            pe += fperc[(size_t)t];
            he += fharm[(size_t)t];
            for (int k = 0; k < 6; ++k) band[k] += fband[(size_t)t * 6 + (size_t)k];
        }
        const long o0 = (long)(b.start * fps), o1 = std::min(nfr, (long)(b.end * fps));
        for (long t = o0; t < o1; ++t) on += onset[(size_t)t];
        b.onset = o1 > o0 ? (float)(on / (double)(o1 - o0)) : 0.0f;
        b.perc = pe + he > 0 ? (float)(pe / (pe + he)) : 0.0f;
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
        // peakiness: a few strong pitch classes (a chord) against a flat spread (noise, drums); harmonic share weighs it
        const float flat = sum > 0 ? (mx - sum / 12.0f) / mx : 0.0f;
        b.tonal = flat * (float)(pe + he > 0 ? he / (pe + he) : 0.0);
        a.bars.push_back(b);
        rmsdb.push_back(b.db);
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

// the most fitting candidate: fit(c) minus similarity to what is picked; no overlap with `taken` unless nothing else fits
const Cand *choose(const std::vector<Cand> &cs, const std::vector<Pad> &taken, const std::vector<const float *> &vecs,
                   float (*fit)(const Cand &), float simw, Rng *rng, int topk, int exclude_bar)
{
    for (int pass = 0; pass < 3; ++pass)
    {
        std::vector<std::pair<float, const Cand *>> ranked;
        for (const Cand &c : cs)
        {
            if (c.bar == exclude_bar) continue;
            bool clash = false;
            for (const Pad &p : taken)
            {
                if (pass == 0 && overlaps(p, c.bar, c.bars)) clash = true;
                if (pass == 1 && p.bar == c.bar) clash = true;   // overlap allowed, the same start is not
            }
            if (clash) continue;
            ranked.push_back({fit(c) - simw * sim_penalty(c, vecs), &c});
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

float fit_loop(const Cand &c) { return c.base; }
float fit_full(const Cand &c) { return 0.4f * c.base + 2.0f * c.fullness; }
float fit_mel(const Cand &c) { return 0.4f * c.base + 2.0f * c.melodic; }
float fit_brk(const Cand &c) { return 0.3f * c.base + 2.5f * c.brk; }
float fit_wild(const Cand &c) { return c.base; }   // the RNG picks among the usable (choose: the best third)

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
    const int LL = clamp_bars(a, o.loop_bars), LB = clamp_bars(a, o.break_bars), LW = clamp_bars(a, o.wild_bars);
    std::vector<Cand> loops = candidates(a, LL, bv), brks = candidates(a, LB, bv), wild = candidates(a, LW, bv);
    // a record with no stretch loud enough everywhere: allow every bar
    if (loops.empty() || brks.empty() || wild.empty())
    {
        Analysis b = a;
        for (Bar &x : b.bars) x.valid = true;
        if (loops.empty()) loops = candidates(b, LL, bv);
        if (brks.empty()) brks = candidates(b, LB, bv);
        if (wild.empty()) wild = candidates(b, LW, bv);
    }
    std::vector<Pad> taken;
    std::vector<const float *> vecs;
    auto take = [&](const Cand *c, int role) {
        if (!c) return;
        taken.push_back(make_pad(a, *c, role));
        vecs.push_back(c->vec);
    };
    // the break first (it is short and the hardest to find), then the two tagged loops, then four more, as different as they can be
    take(choose(brks, taken, vecs, fit_brk, 0.0f, nullptr, 1, -1), ROLE_BREAK);
    take(choose(loops, taken, vecs, fit_full, 0.3f, nullptr, 1, -1), ROLE_FULLMIX);
    take(choose(loops, taken, vecs, fit_mel, 0.3f, nullptr, 1, -1), ROLE_MELODIC);
    for (int i = 0; i < 4; ++i) take(choose(loops, taken, vecs, fit_loop, 0.8f, nullptr, 1, -1), ROLE_LOOP);
    Rng rng(o.seed);
    if (const Cand *w = choose(wild, taken, vecs, fit_wild, 0.0f, &rng, 1000, -1))
    {
        take(w, ROLE_WILD);
        taken.back().mod = (int)(rng.next() % 3);
    }
    // order: the six loops by time, then the break, then the wild card
    std::vector<Pad> loopsel, rest;
    for (const Pad &p : taken) (p.role == ROLE_BREAK || p.role == ROLE_WILD ? rest : loopsel).push_back(p);
    std::sort(loopsel.begin(), loopsel.end(), [](const Pad &x, const Pad &y) { return x.bar < y.bar; });
    // a short record: fill the loop pads by repeating the best
    while (!loopsel.empty() && loopsel.size() < 6) loopsel.push_back(loopsel[loopsel.size() % std::max<size_t>(1, loopsel.size())]);
    pads = loopsel;
    Pad brk, wl;
    bool hb = false, hw = false;
    for (const Pad &p : rest) { if (p.role == ROLE_BREAK) { brk = p; hb = true; } else { wl = p; hw = true; } }
    if (!hb && !pads.empty()) { brk = pads.front(); brk.role = ROLE_BREAK; }
    if (!hw && !pads.empty()) { wl = pads.back(); wl.role = ROLE_WILD; }
    if (pads.empty()) return pads;
    pads.push_back(brk);
    pads.push_back(wl);
    return pads;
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
    float (*fit)(const Cand &) = role == ROLE_BREAK ? fit_brk : role == ROLE_MELODIC ? fit_mel : role == ROLE_FULLMIX ? fit_full
                               : role == ROLE_WILD ? fit_wild : fit_loop;
    Rng rng(seed);
    const Cand *c = choose(cs, others, vecs, fit, 0.0f, &rng, role == ROLE_WILD ? 1000 : 5, pads[(size_t)idx].bar);
    if (!c) return false;
    const int mod = role == ROLE_WILD ? (int)(rng.next() % 3) : MOD_NONE;
    pads[(size_t)idx] = make_pad(a, *c, role);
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
