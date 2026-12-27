#include "listen.h"
#include "fft.h"
#include "listen_weights.h"
#include <algorithm>
#include <cmath>

namespace cd {
namespace {

const int SR = 11025, HOP = 441, WIN = 1024, NB = 64;
const int FRAMES = 8;            // spectrum frames per answer (three halvings in time)
const int CHUNK = 64, CTX = 5;   // answers worked out at a time, and extra ones on both sides (the network sees 4 answers each way)

// the network's ear: 64 bands, evenly spaced in pitch from 35 Hz to 5.4 kHz (net.py bank())
struct Bands
{
    std::vector<float> w;        // the used bins of all bands one after the other
    int first[NB], count[NB];
    Bands()
    {
        const double lo = 35.0, hi = 5400.0, bin = (double)SR / WIN;
        auto edge = [&](int i) { return lo * std::pow(hi / lo, (double)(i - 1) / (NB - 1)); };
        for (int b = 0; b < NB; ++b)
        {
            const double a = edge(b), c = edge(b + 1), d = edge(b + 2);
            std::vector<double> v((size_t)WIN / 2 + 1, 0.0);
            double sum = 0;
            for (size_t k = 0; k < v.size(); ++k) { const double f = (double)k * bin; v[k] = std::max(0.0, std::min((f - a) / (c - a), (d - f) / (d - c))); sum += v[k]; }
            if (sum < 1.0)
            {   // narrower than a bin: between the two nearest
                std::fill(v.begin(), v.end(), 0.0);
                const double k = c / bin;
                const size_t j = (size_t)k;
                v[j] = 1.0 - (k - (double)j); v[j + 1] = k - (double)j;
                sum = 1.0;
            }
            int f = -1, l = -1;
            for (size_t k = 0; k < v.size(); ++k) if (v[k] > 0) { if (f < 0) f = (int)k; l = (int)k; }
            first[b] = f; count[b] = l - f + 1;
            for (int k = f; k <= l; ++k) w.push_back((float)(v[(size_t)k] / sum));
        }
    }
};

struct Map   // channels x rows (bands) x columns (time)
{
    int c = 0, h = 0, w = 0;
    std::vector<float> v;
    void size(int c_, int h_, int w_) { c = c_; h = h_; w = w_; v.assign((size_t)c * h * w, 0.0f); }
    float *at(int ch, int r) { return v.data() + ((size_t)ch * h + r) * w; }
    const float *at(int ch, int r) const { return v.data() + ((size_t)ch * h + r) * w; }
};

// one convolution (weights: whole numbers -127..127 times a scale per output), then max(0, x) except after the last
void conv(const ListenLayer &l, const Map &x, Map &y, std::vector<float> &wf, bool last)
{
    y.size(l.out, (x.h + 2 * l.ph - l.kh) / l.sh + 1, (x.w + 2 * l.pw - l.kw) / l.sw + 1);
    const size_t per = (size_t)l.in * l.kh * l.kw;
    wf.resize(per);
    for (int o = 0; o < l.out; ++o)
    {
        const signed char *q = l.w + per * o;
        for (size_t i = 0; i < per; ++i) wf[i] = (float)q[i] * l.scale[o];
        for (int r = 0; r < y.h; ++r)
        {
            float *out = y.at(o, r);
            for (int t = 0; t < y.w; ++t) out[t] = l.bias[o];
            for (int i = 0; i < l.in; ++i)
                for (int kr = 0; kr < l.kh; ++kr)
                {
                    const int ir = r * l.sh - l.ph + kr;
                    if (ir < 0 || ir >= x.h) continue;
                    const float *in = x.at(i, ir);
                    for (int kt = 0; kt < l.kw; ++kt)
                    {
                        const float w = wf[((size_t)i * l.kh + kr) * l.kw + kt];
                        const int off = kt - l.pw;                       // column in = t * sw + off
                        const int t0 = off < 0 ? (-off + l.sw - 1) / l.sw : 0, t1 = std::min(y.w, (x.w - 1 - off) / l.sw + 1);
                        const float *src = in + off;
                        if (l.sw == 1) for (int t = t0; t < t1; ++t) out[t] += w * src[t];
                        else for (int t = t0; t < t1; ++t) out[t] += w * src[t * l.sw];
                    }
                }
            if (!last) for (int t = 0; t < y.w; ++t) out[t] = std::max(0.0f, out[t]);
        }
    }
}

} // namespace

float Parts::level(Part p, double t0, double t1) const
{
    const long n = (long)steps();
    if (n < 1 || step <= 0) return -60.0f;
    const long i = std::max(0L, std::min(n - 1, (long)(t0 / step + 0.5))), j = std::min(n, std::max(i + 1, (long)(t1 / step + 0.5)));
    double e = 0;
    for (long k = i; k < j; ++k) e += std::pow(10.0, db[(size_t)k * NPARTS + p] / 10.0);
    return (float)(10.0 * std::log10(e / (double)(j - i) + 1e-10));
}

Parts listen(const float *s, size_t n, double sr)
{
    Parts out;
    if (!s || std::fabs(sr - SR) > 1.0 || n < (size_t)SR) return out;
    // levels are against the record's loud seconds (the 90th percentile)
    std::vector<float> rms;
    for (size_t i = 0; i + SR <= n; i += SR)
    {
        double e = 0;
        for (size_t k = i; k < i + SR; ++k) e += (double)s[k] * s[k];
        rms.push_back((float)std::sqrt(e / SR));
    }
    std::sort(rms.begin(), rms.end());
    const double pos = 0.9 * (double)(rms.size() - 1);
    const size_t p0 = (size_t)pos;
    const double ref = rms[p0] + (pos - (double)p0) * (rms[std::min(p0 + 1, rms.size() - 1)] - rms[p0]);
    if (!(ref > 1e-6)) return out;
    const float norm = (float)(1.0 / (ref * ref * (WIN * (double)WIN / 16.0)));

    static const Bands bands;
    const long nans = ((long)(n / HOP) + 1) / FRAMES;
    out.step = (double)HOP * FRAMES / SR;
    out.db.resize((size_t)nans * NPARTS);
    Fft f(WIN);
    std::vector<cpx> buf((size_t)WIN);
    std::vector<float> mag((size_t)WIN / 2 + 1), mag2((size_t)WIN / 2 + 1), wf;
    Map x, y;
    for (long c0 = 0; c0 < nans; c0 += CHUNK)
    {
        const long c1 = std::min(nans, c0 + CHUNK), a = std::max(0L, c0 - CTX), b = std::min(nans, c1 + CTX);
        x.size(1, NB, (int)(b - a) * FRAMES);
        for (int t = 0; t < x.w; ++t)
        {
            const long at = ((long)t + a * FRAMES) * HOP - WIN / 2;
            if (t % 2 == 0) f.mag2(s, n, at, at + HOP, buf, mag.data(), mag2.data());
            else mag.swap(mag2);
            const float *w = bands.w.data();
            for (int k = 0; k < NB; ++k)
            {
                float e = 0;
                for (int i = 0; i < bands.count[k]; ++i) { const float m = mag[(size_t)(bands.first[k] + i)]; e += *w++ * m * m; }
                x.at(0, k)[t] = 0.5f * std::log10(e * norm + 1e-9f);          // dB / 20
            }
        }
        for (int l = 0; l < LISTEN_LAYERS; ++l)
        {
            if (l == LISTEN_FLAT) { x.c *= x.h; x.h = 1; }                     // bands become channels
            conv(LISTEN[l], x, y, wf, l == LISTEN_LAYERS - 1);
            std::swap(x, y);
        }
        for (long t = c0; t < c1; ++t) for (int p = 0; p < NPARTS; ++p) out.db[(size_t)t * NPARTS + p] = 20.0f * x.at(p, 0)[t - a];
    }
    return out;
}

} // namespace cd
