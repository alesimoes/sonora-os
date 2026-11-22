// SPDX-License-Identifier: GPL-3.0-or-later
//
// Blind chorus / doubling detector. A delayed copy y = x + a x(t - d) turns
// the power spectrum into a comb, 1 + a^2 + 2a cos(w d); dividing the
// spectrum by its local mean (a boxcar over a few comb periods) leaves the
// ripple and removes the stem's own colour, so the inverse transform of the
// whitened spectrum peaks at d with height about a / (1 + a^2) (the
// cepstrum-family echo detector, A. M. Noll 1967, with a spectral
// normalisation instead of the log). Following d block by block exposes a
// sweep: depth is the spread of the lag, rate the period of its
// autocorrelation. Tonal sustained material produces false combs at its own
// pitch period; the descriptor is honest about that in the reason and never
// grades above Approximate.
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <string>

#include "refx_descriptors.h"
#include "refx_signal.h"
#include "sonora/dsp/fft.h"


namespace sonora::analyze {

namespace {

constexpr std::size_t kBlock = 4096;   // 85 ms at 48 kHz: more bins, less noise in the peak
constexpr std::size_t kFft = 8192;
constexpr double kHopS = 0.02;
constexpr double kMinLagMs = 6.0, kMaxLagMs = 35.0;
constexpr int kSmoothBins = 8;         // 17 bins = 100 Hz: wider than the comb period of 35 ms (29 Hz)
constexpr double kMinStrength = 0.05;
constexpr double kMinZ = 6.0;
constexpr double kMinValid = 0.4;      // fraction of loud blocks that must show a copy
constexpr double kMinPeriodicity = 0.4;
constexpr double kExcerptS = 10.0;
constexpr double kCombMaxHz = 2000.0;

struct Track {
    std::vector<double> lag_ms;  // NaN = no copy in that block
    std::vector<double> strength;
};

// One block: whitened autocorrelation, strongest peak in 4..35 ms.
bool block_peak(const sonora::dsp::Fft& fft, const double* x, double rate, double& lag_ms, double& strength, double& z) {
    const double pi = 3.14159265358979323846;
    std::vector<std::complex<double>> f(kFft);
    for (std::size_t i = 0; i < kBlock; ++i) f[i] = x[i] * (0.5 - 0.5 * std::cos(2.0 * pi * double(i) / double(kBlock)));
    fft.forward(f.data());
    const std::size_t half = kFft / 2;
    std::vector<double> p(half + 1);
    for (std::size_t k = 0; k <= half; ++k) p[k] = std::norm(f[k]);
    // Whiten: p / local mean, running sum over +-kSmoothBins (edges clipped).
    std::vector<double> w(half + 1);
    for (std::size_t k = 0; k <= half; ++k) {
        const std::size_t lo = k >= std::size_t(kSmoothBins) ? k - kSmoothBins : 0;
        const std::size_t hi = std::min(half, k + kSmoothBins);
        double m = 0.0;
        for (std::size_t j = lo; j <= hi; ++j) m += p[j];
        m /= double(hi - lo + 1);
        w[k] = m > 1e-18 ? p[k] / m : 1.0;
    }
    // Only the comb below 2 kHz: a sweeping delay smears the comb in
    // proportion to frequency, so the highs would only add noise to the peak.
    const std::size_t kmax = static_cast<std::size_t>(kCombMaxHz * double(kFft) / rate);
    for (std::size_t k = 0; k <= half; ++k) w[k] = k <= kmax ? w[k] : 0.0;
    for (std::size_t k = 0; k <= half; ++k) f[k] = w[k];
    for (std::size_t k = 1; k < half; ++k) f[kFft - k] = w[k];
    fft.inverse(f.data());
    const double r0 = f[0].real();
    if (r0 <= 0.0) return false;
    const std::size_t lo = static_cast<std::size_t>(kMinLagMs * 1e-3 * rate);
    const std::size_t hi = static_cast<std::size_t>(kMaxLagMs * 1e-3 * rate);
    std::size_t best = lo;
    for (std::size_t l = lo; l <= hi && l + 1 < kFft; ++l)
        if (f[l].real() > f[best].real()) best = l;
    const double a = f[best - 1].real(), b = f[best].real(), c = f[best + 1].real();
    const double den = a - 2.0 * b + c;
    const double frac = std::fabs(den) > 1e-12 ? std::min(std::max(0.5 * (a - c) / den, -0.5), 0.5) : 0.0;
    lag_ms = (double(best) + frac) * 1000.0 / rate;
    strength = b / r0;
    // How far the peak stands above the other lags: median and MAD of the
    // searched range stand in for the estimate's noise (a peak among 1400
    // lags of Gaussian noise rarely passes 4 sigma; the gate is 6).
    std::vector<double> range;
    for (std::size_t l = lo; l <= hi && l + 1 < kFft; ++l) range.push_back(f[l].real());
    const double med = refx::percentile(range, 0.5);
    for (double& v : range) v = std::fabs(v - med);
    const double sigma = 1.4826 * refx::percentile(range, 0.5);
    z = sigma > 1e-12 ? (b - med) / sigma : 0.0;
    return true;
}

Track follow(const std::vector<double>& x, double rate) {
    Track t;
    sonora::dsp::Fft fft;
    if (!fft.prepare(static_cast<std::uint32_t>(kFft))) return t;
    const std::size_t hop = std::max<std::size_t>(1, static_cast<std::size_t>(kHopS * rate));
    double peak_e = 0.0;
    std::vector<double> energy;
    for (std::size_t s = 0; s + kBlock <= x.size(); s += hop) {
        double e = 0.0;
        for (std::size_t i = s; i < s + kBlock; ++i) e += x[i] * x[i];
        energy.push_back(e);
        peak_e = std::max(peak_e, e);
    }
    std::size_t b = 0;
    for (std::size_t s = 0; s + kBlock <= x.size(); s += hop, ++b) {
        if (energy[b] < peak_e * 1e-4) continue;  // quiet blocks say nothing
        double lag = 0.0, st = 0.0, z = 0.0;
        if (!block_peak(fft, &x[s], rate, lag, st, z)) continue;
        t.lag_ms.push_back((z >= kMinZ && st >= kMinStrength) ? lag : std::nan(""));
        t.strength.push_back(st);
    }
    return t;
}

// Autocorrelation of the mean-removed lag track (gaps filled by the median),
// first positive peak after the first zero crossing: its position is the
// sweep period, its height the periodicity.
void sweep(const std::vector<double>& lag, double med, double& rate_hz, double& periodicity) {
    rate_hz = 0.0;
    periodicity = 0.0;
    const std::size_t n = lag.size();
    if (n < 32) return;
    // Gaps (blocks with no copy found) are bridged linearly, so a sweep
    // seen on every other block keeps its shape; the ends hold the nearest.
    std::vector<double> d(n);
    double var = 0.0;
    std::size_t prev = n;  // index of the last valid block
    for (std::size_t i = 0; i < n; ++i) {
        if (std::isnan(lag[i])) continue;
        const std::size_t from = prev == n ? 0 : prev + 1;
        for (std::size_t j = from; j < i; ++j) {
            const double t = prev == n ? 1.0 : double(j - prev) / double(i - prev);
            d[j] = (prev == n ? lag[i] : lag[prev] + t * (lag[i] - lag[prev])) - med;
        }
        d[i] = lag[i] - med;
        prev = i;
    }
    for (std::size_t j = prev == n ? 0 : prev + 1; j < n; ++j) d[j] = (prev == n ? med : lag[prev]) - med;
    for (double v : d) var += v * v;
    if (var <= 1e-12) return;
    const std::size_t max_k = std::min<std::size_t>(n / 2, static_cast<std::size_t>(5.0 / kHopS));  // down to 0.2 Hz
    std::vector<double> ac(max_k + 1);
    for (std::size_t k = 0; k <= max_k; ++k) {
        double s = 0.0;
        for (std::size_t i = 0; i + k < n; ++i) s += d[i] * d[i + k];
        ac[k] = s / var * double(n) / double(n - k);  // unbiased: do not penalise long lags
    }
    std::size_t k = 1;
    while (k < max_k && ac[k] > 0.0) ++k;
    // The first clear peak is the period; later ones are its multiples.
    std::size_t best = 0;
    for (; k < max_k && !best; ++k)
        if (ac[k] > ac[k - 1] && ac[k] >= ac[k + 1] && ac[k] >= kMinPeriodicity) best = k;
    if (best) {
        periodicity = std::min(std::max(ac[best], 0.0), 1.0);
        rate_hz = 1.0 / (double(best) * kHopS);
    }
}

}  // namespace

bool RefxModulationDescriptor::describe(const RefxStemAudio& stem, double, RefxEffect& out, std::string& error) {
    out = RefxEffect{};
    out.kind = RefxKind::Modulation;
    out.method = RefxMethod::Dsp;
    out.grade = RefxGrade::NotReached;
    if (stem.audio.left.size() != stem.audio.right.size()) {
        error = "modulation: channels differ in length";
        return false;
    }
    if (refx::leak_blocks_time_based(stem)) {
        out.reason = "the stem leaks the other stems too much (" + std::to_string(int(std::lround(stem.leak_db))) +
                     " dB): their doubled parts would be read as this stem's";
        return true;
    }
    const RefxStereo ex = refx::loudest_excerpt(stem.audio, kExcerptS);
    std::vector<double> mid, side;
    refx::mid_side(ex, mid, side);
    const Track t = follow(mid, ex.sample_rate);
    std::vector<double> valid;
    for (double l : t.lag_ms)
        if (!std::isnan(l)) valid.push_back(l);
    const double frac = t.lag_ms.empty() ? 0.0 : double(valid.size()) / double(t.lag_ms.size());
    if (t.lag_ms.size() < 32 || frac < kMinValid) {
        out.reason = "no stable delayed copy at 4-35 ms found (no chorus or doubling, or too little material)";
        return true;
    }
    const double med = refx::percentile(valid, 0.5);
    std::vector<double> strengths;
    for (std::size_t i = 0; i < t.lag_ms.size(); ++i)
        if (!std::isnan(t.lag_ms[i])) strengths.push_back(t.strength[i]);
    double rate_hz = 0.0, periodicity = 0.0;
    sweep(t.lag_ms, med, rate_hz, periodicity);
    const bool periodic = periodicity >= kMinPeriodicity;
    out.params = {{"delay_ms", med},
                  {"depth_ms", 0.5 * (refx::percentile(valid, 0.95) - refx::percentile(valid, 0.05))},
                  {"rate_hz", periodic ? rate_hz : 0.0},
                  {"comb_strength", refx::percentile(strengths, 0.5)},
                  {"periodicity", periodicity},
                  {"valid_blocks", frac}};
    out.grade = RefxGrade::Approximate;
    out.reason = periodic ? "blind estimate: a delayed copy whose delay sweeps periodically (chorus-like); tonal "
                            "material can fake the comb"
                          : "blind estimate: a delayed copy without a periodic sweep (doubling, slap or the "
                            "stem's own pitch period)";
    return true;
}

}  // namespace sonora::analyze
