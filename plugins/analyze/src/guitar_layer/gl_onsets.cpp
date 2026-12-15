// SPDX-License-Identifier: GPL-3.0-or-later
#include "gl_onsets.h"

#include <algorithm>
#include <cmath>
#include <complex>

#include "sonora/dsp/fft.h"

namespace sonora::analyze::guitar_layer {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kHopS = 0.005;
constexpr double kWindowS = 0.023;
constexpr double kPickHalfS = 0.03;    // a peak is the largest this far each side
constexpr double kMeanHalfS = 0.1;     // ... and above the mean this far each side
constexpr double kMinGapS = 0.05;
constexpr double kLowHz = 80.0, kHighHz = 8000.0;
constexpr double kPhaseWeight = 0.3;
constexpr double kGateDb = 50.0;       // below the loudest hop by more: no onset

double princarg(double a) { return a - 2.0 * kPi * std::round(a / (2.0 * kPi)); }

std::uint32_t pow2_at_least(double v) {
    std::uint32_t n = 64;
    while (double(n) < v) n <<= 1;
    return n;
}

double percentile(std::vector<double> v, double p) {
    if (v.empty()) return 0.0;
    const std::size_t k = std::min(v.size() - 1, static_cast<std::size_t>(p * double(v.size())));
    std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(k), v.end());
    return v[k];
}

std::size_t frames(std::size_t samples, std::size_t hop) { return samples / hop + 1; }

// Log spectral flux and magnitude-weighted phase deviation per hop.
bool onset_functions(const Mono& m, std::size_t hop, std::vector<double>& sf, std::vector<double>& pd,
                     const std::atomic<bool>* cancel) {
    float peak = 0.0f;
    for (const float v : m.samples) peak = std::max(peak, std::fabs(v));
    const std::size_t count = frames(m.size(), hop);
    sf.assign(count, 0.0);
    pd.assign(count, 0.0);
    if (peak < 1e-6f) return true;
    const std::uint32_t win = pow2_at_least(m.rate * kWindowS);
    dsp::RealFft fft;
    fft.prepare(win);
    std::vector<double> w(win), frame(win);
    for (std::uint32_t i = 0; i < win; ++i) w[i] = 0.5 - 0.5 * std::cos(2.0 * kPi * (i + 0.5) / win);
    std::vector<std::complex<double>> x(win / 2 + 1);
    const double bin_hz = m.rate / win;
    const std::size_t lo = static_cast<std::size_t>(kLowHz / bin_hz);
    const std::size_t hi = std::min<std::size_t>(win / 2, static_cast<std::size_t>(std::min(kHighHz, 0.45 * m.rate) / bin_hz));
    std::vector<double> prev_l(win / 2 + 1, 0.0), ph1(win / 2 + 1, 0.0), ph2(win / 2 + 1, 0.0);
    const double scale = 4.0 / win;   // a full-scale sine peaks near 1
    for (std::size_t t = 0; t < count; ++t) {
        if ((t & 511) == 0 && cancel && cancel->load()) return false;
        const std::int64_t start = std::int64_t(t * hop) - std::int64_t(win / 2);
        for (std::uint32_t i = 0; i < win; ++i) {
            const std::int64_t s = start + i;
            double v = 0.0;
            if (s >= 1 && s < std::int64_t(m.size()))
                v = (double(m.samples[std::size_t(s)]) - 0.97 * m.samples[std::size_t(s - 1)]) / peak;
            frame[i] = w[i] * v;
        }
        fft.forward(frame.data(), x.data());
        double flux = 0.0, dev = 0.0;
        for (std::size_t k = lo; k < hi; ++k) {
            const double mag = std::abs(x[k]) * scale;
            const double l = std::log1p(100.0 * mag);
            flux += std::max(0.0, l - prev_l[k]);
            const double ph = std::arg(x[k]);
            if (t >= 2) dev += mag * std::fabs(princarg(ph - 2.0 * ph1[k] + ph2[k]));
            prev_l[k] = l;
            ph2[k] = ph1[k];
            ph1[k] = ph;
        }
        sf[t] = flux;
        pd[t] = dev;
    }
    return true;
}

std::vector<double> combine(const std::vector<double>& sf, const std::vector<double>& pd) {
    const double s = std::max(percentile(sf, 0.99), 1e-12);
    const double p = std::max(percentile(pd, 0.99), 1e-12);
    std::vector<double> raw(sf.size()), odf(sf.size());
    for (std::size_t t = 0; t < sf.size(); ++t) raw[t] = sf[t] / s + kPhaseWeight * pd[t] / p;
    for (std::size_t t = 0; t < raw.size(); ++t) {
        const double a = raw[t > 0 ? t - 1 : t], c = raw[t + 1 < raw.size() ? t + 1 : t];
        odf[t] = 0.25 * a + 0.5 * raw[t] + 0.25 * c;
    }
    return odf;
}

bool is_peak(const std::vector<double>& odf, std::size_t t, std::size_t half, std::size_t mean_half, double delta,
             double floor) {
    if (odf[t] < floor) return false;
    const std::size_t a = t > half ? t - half : 0, b = std::min(odf.size(), t + half + 1);
    for (std::size_t i = a; i < b; ++i)
        if (odf[i] > odf[t] || (odf[i] == odf[t] && i < t)) return false;
    const std::size_t ma = t > mean_half ? t - mean_half : 0, mb = std::min(odf.size(), t + mean_half + 1);
    double mean = 0.0;
    for (std::size_t i = ma; i < mb; ++i) mean += odf[i];
    mean /= double(mb - ma);
    return odf[t] >= mean + delta;
}

// The hop where the level starts its rise into the peak at `p`: the quietest
// hop just before it, then the first hop 30 % of the way up from there.
std::size_t backtrack(const Envelope& env, std::size_t p) {
    const std::size_t n = env.db.size();
    const std::size_t a = p > 4 ? p - 4 : 0;
    std::size_t lo = a;
    for (std::size_t i = a; i <= std::min(n - 1, p + 2); ++i)
        if (env.db[i] < env.db[lo]) lo = i;
    double top = env.db[lo];
    const std::size_t end = std::min(n - 1, p + 6);
    for (std::size_t i = lo; i <= end; ++i) top = std::max(top, env.db[i]);
    const double rise = env.db[lo] + 0.3 * (top - env.db[lo]);
    for (std::size_t i = lo; i <= end; ++i)
        if (env.db[i] >= rise) return i;
    return p;
}

}  // namespace

double Envelope::at(std::int64_t frame) const {
    if (db.empty()) return -200.0;
    const std::size_t i = frame <= 0 ? 0 : std::min(db.size() - 1, std::size_t(frame) / hop);
    return db[i];
}

Envelope make_envelope(const Mono& m) {
    Envelope e;
    e.hop = std::max<std::size_t>(1, static_cast<std::size_t>(std::lround(m.rate * kHopS)));
    const std::size_t count = frames(m.size(), e.hop);
    e.db.resize(count);
    for (std::size_t t = 0; t < count; ++t) {
        const std::size_t c = t * e.hop;
        e.db[t] = rms_db(m, c > e.hop ? c - e.hop : 0, c + e.hop);
    }
    return e;
}

bool detect_onsets(const Mono& m, const Envelope& env, std::vector<Onset>& out, const std::atomic<bool>* cancel) {
    out.clear();
    std::vector<double> sf, pd;
    if (!onset_functions(m, env.hop, sf, pd, cancel)) return false;
    const std::vector<double> odf = combine(sf, pd);
    if (odf.empty()) return true;
    const double top = percentile(odf, 0.99);
    if (!(top > 0.0)) return true;
    const double loudest = *std::max_element(env.db.begin(), env.db.end());
    const auto hops = [&](double s) { return static_cast<std::size_t>(std::lround(s / kHopS)); };
    std::vector<std::size_t> peaks;
    for (std::size_t t = 0; t < odf.size(); ++t) {
        if (env.db[std::min(t, env.db.size() - 1)] < loudest - kGateDb && env.db[std::min(t + 4, env.db.size() - 1)] < loudest - kGateDb)
            continue;
        if (!is_peak(odf, t, hops(kPickHalfS), hops(kMeanHalfS), 0.07 * top, 0.12 * top)) continue;
        if (!peaks.empty() && t - peaks.back() < hops(kMinGapS)) {
            if (odf[t] > odf[peaks.back()]) peaks.back() = t;
            continue;
        }
        peaks.push_back(t);
    }
    std::int64_t last = -1;
    for (const std::size_t p : peaks) {
        const std::int64_t at = std::int64_t(backtrack(env, p) * env.hop);
        if (at <= last) continue;
        out.push_back({at, std::min(1.0, odf[p] / top)});
        last = at;
    }
    return true;
}

}  // namespace sonora::analyze::guitar_layer
