// SPDX-License-Identifier: GPL-3.0-or-later
#include "refx_signal.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>

#include "sonora/dsp/fft.h"

namespace sonora::analyze::refx {

namespace {

struct Biquad {
    double b0, b1, b2, a1, a2;
};

// RBJ Audio EQ Cookbook, Butterworth Q, high-pass or low-pass.
Biquad butter(double rate, double hz, bool high) {
    const double pi = 3.14159265358979323846;
    const double w = 2.0 * pi * hz / rate;
    const double c = std::cos(w), alpha = std::sin(w) / (2.0 * 0.70710678118654752);
    const double a0 = 1.0 + alpha;
    Biquad q;
    const double sign = high ? 1.0 : -1.0;
    q.b0 = (1.0 + sign * c) / 2.0 / a0;
    q.b1 = -sign * (1.0 + sign * c) / a0;
    q.b2 = q.b0;
    q.a1 = -2.0 * c / a0;
    q.a2 = (1.0 - alpha) / a0;
    return q;
}

void run(const Biquad& q, std::vector<double>& x) {
    double z1 = 0.0, z2 = 0.0;
    for (double& v : x) {
        const double y = q.b0 * v + z1;
        z1 = q.b1 * v - q.a1 * y + z2;
        z2 = q.b2 * v - q.a2 * y;
        v = y;
    }
}

std::size_t pow2_at_least(std::size_t n) {
    std::size_t p = 4;
    while (p < n) p <<= 1;
    return p;
}

}  // namespace

void mid_side(const RefxStereo& in, std::vector<double>& mid, std::vector<double>& side) {
    const std::size_t n = std::min(in.left.size(), in.right.size());
    mid.resize(n);
    side.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        mid[i] = 0.5 * (double(in.left[i]) + double(in.right[i]));
        side[i] = 0.5 * (double(in.left[i]) - double(in.right[i]));
    }
}

std::vector<double> band(const std::vector<double>& x, double rate, double lo_hz, double hi_hz) {
    std::vector<double> y = x;
    if (lo_hz > 0.0) run(butter(rate, lo_hz, true), y);
    if (hi_hz > 0.0 && hi_hz < 0.45 * rate) run(butter(rate, hi_hz, false), y);
    return y;
}

std::vector<double> cross_correlation(const std::vector<double>& a, const std::vector<double>& b,
                                      std::size_t max_lag) {
    const std::size_t n = std::min(a.size(), b.size());
    std::vector<double> out(2 * max_lag + 1, 0.0);
    if (n < 2) return out;
    const std::size_t size = pow2_at_least(2 * n);
    sonora::dsp::Fft fft;
    if (!fft.prepare(static_cast<std::uint32_t>(size))) return out;
    std::vector<std::complex<double>> fa(size), fb(size);
    double ea = 0.0, eb = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        fa[i] = a[i];
        fb[i] = b[i];
        ea += a[i] * a[i];
        eb += b[i] * b[i];
    }
    if (ea <= 0.0 || eb <= 0.0) return out;
    fft.forward(fa.data());
    fft.forward(fb.data());
    // r[lag] = sum_t a[t] b[t + lag]  <->  conj(A) * B
    for (std::size_t k = 0; k < size; ++k) fa[k] = std::conj(fa[k]) * fb[k];
    fft.inverse(fa.data());
    const double norm = 1.0 / std::sqrt(ea * eb);
    for (std::size_t i = 0; i <= 2 * max_lag; ++i) {
        const long lag = long(i) - long(max_lag);
        const std::size_t at = lag >= 0 ? std::size_t(lag) : size - std::size_t(-lag);
        out[i] = fa[at].real() * norm;
    }
    return out;
}

std::vector<double> frame_db(const std::vector<double>& x, std::size_t hop) {
    std::vector<double> out;
    if (hop == 0) return out;
    for (std::size_t s = 0; s + hop <= x.size(); s += hop) {
        double e = 0.0;
        for (std::size_t i = s; i < s + hop; ++i) e += x[i] * x[i];
        out.push_back(10.0 * std::log10(std::max(e / double(hop), 1e-12)));
    }
    return out;
}

double percentile(std::vector<double> v, double p) {
    if (v.empty()) return 0.0;
    std::sort(v.begin(), v.end());
    const double pos = std::min(std::max(p, 0.0), 1.0) * double(v.size() - 1);
    return v[static_cast<std::size_t>(pos + 0.5)];
}

RefxStereo loudest_excerpt(const RefxStereo& in, double seconds) {
    const std::size_t n = std::min(in.left.size(), in.right.size());
    const std::size_t want = static_cast<std::size_t>(seconds * in.sample_rate);
    if (n <= want || want == 0) return in;
    const std::size_t block = std::max<std::size_t>(1, static_cast<std::size_t>(0.5 * in.sample_rate));
    const std::size_t step = std::max<std::size_t>(1, want / 4096);
    std::size_t best = 0;
    double best_e = -1.0;
    for (std::size_t s = 0; s + want <= n; s += block) {
        double e = 0.0;
        for (std::size_t i = s; i < s + want; i += step)
            e += double(in.left[i]) * double(in.left[i]) + double(in.right[i]) * double(in.right[i]);
        if (e > best_e) {
            best_e = e;
            best = s;
        }
    }
    RefxStereo out;
    out.sample_rate = in.sample_rate;
    out.left.assign(in.left.begin() + long(best), in.left.begin() + long(best + want));
    out.right.assign(in.right.begin() + long(best), in.right.begin() + long(best + want));
    return out;
}

}  // namespace sonora::analyze::refx
