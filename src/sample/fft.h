// The one FFT of the record analysis (analysis.cpp, listen.cpp): radix 2, Hann window, magnitudes.
#pragma once
#include <cmath>
#include <complex>
#include <cstddef>
#include <vector>

namespace cd {

using cpx = std::complex<float>;

struct Fft
{
    int n;
    std::vector<cpx> tw;
    std::vector<int> rev;
    std::vector<float> win;   // Hann
    explicit Fft(int n_) : n(n_), tw((size_t)n_ / 2), rev((size_t)n_), win((size_t)n_)
    {
        for (int i = 0; i < n / 2; ++i) tw[(size_t)i] = std::polar(1.0f, (float)(-2.0 * M_PI * i / n));
        int bits = 0;
        while ((1 << bits) < n) ++bits;
        for (int i = 0; i < n; ++i)
        {
            int r = 0;
            for (int b = 0; b < bits; ++b) if (i & (1 << b)) r |= 1 << (bits - 1 - b);
            rev[(size_t)i] = r;
        }
        for (int i = 0; i < n; ++i) win[(size_t)i] = (float)(0.5 - 0.5 * std::cos(2.0 * M_PI * i / n));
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
    // two frames in one go, one in the real and one in the imaginary half: the same answers as mag() twice, for half the work
    void mag2(const float *s, size_t len, long at0, long at1, std::vector<cpx> &buf, float *out0, float *out1) const
    {
        for (int i = 0; i < n; ++i)
        {
            const long k = at0 + i, l = at1 + i;
            buf[(size_t)i] = cpx(k >= 0 && (size_t)k < len ? s[k] * win[(size_t)i] : 0.0f, l >= 0 && (size_t)l < len ? s[l] * win[(size_t)i] : 0.0f);
        }
        run(buf);
        for (int i = 0; i <= n / 2; ++i)
        {
            const cpx a = buf[(size_t)i], b = buf[(size_t)((n - i) & (n - 1))];
            const float r0 = a.real() + b.real(), i0 = a.imag() - b.imag(), r1 = a.imag() + b.imag(), i1 = b.real() - a.real();
            out0[i] = 0.5f * std::sqrt(r0 * r0 + i0 * i0);
            out1[i] = 0.5f * std::sqrt(r1 * r1 + i1 * i1);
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

} // namespace cd
