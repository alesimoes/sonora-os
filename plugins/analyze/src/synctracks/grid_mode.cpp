// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/grid_mode.h"

#include <algorithm>
#include <cmath>
#include <complex>

#include "synctracks/sync_math.h"

namespace sonora::analyze::synctracks {

namespace {

constexpr double kPi = 3.14159265358979323846;

// The fitted grid (5.4), click class only: t0 + P * (n + q/4), fitted to
// the reference's strong onsets by a trimmed least-squares line through
// (sixteenth index, onset). A phase taken as the median distance to the
// tempo pass's t0 left a 6.6 ms phase error and, with the period's own
// error, a ramp over the song (S26, measured 2026-12-01). The session's own
// beats are kept as given and moved onto the detector's time base by the
// median distance from the beats to the reference's nearest onsets.
bool fit_grid_line(const TempoEstimate& t, const std::vector<Onset>& ref, double rate, double& a, double& b) {
    const double six = t.period / 4.0;
    const double first = t.t0 - std::floor(t.t0 / six) * six;
    std::vector<double> xs, ys;
    for (const Onset& o : ref) {
        if (o.strength < kStrongOnset) continue;
        const double s = std::round((o.peak - first) / six);
        if (std::fabs(o.peak - (first + s * six)) < ms_to_frames(rate, 30.0)) xs.push_back(s), ys.push_back(o.peak);
    }
    a = first, b = six;
    std::vector<bool> use(xs.size(), true);
    for (int pass = 0; pass < 3; ++pass) {
        double n = 0.0, sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0;
        for (std::size_t i = 0; i < xs.size(); ++i)
            if (use[i]) n += 1.0, sx += xs[i], sy += ys[i], sxx += xs[i] * xs[i], sxy += xs[i] * ys[i];
        const double den = n * sxx - sx * sx;
        if (n < 8.0 || !(std::fabs(den) > 0.0)) return pass > 0;
        b = (n * sxy - sx * sy) / den;
        a = (sy - b * sx) / n;
        std::vector<double> r;
        for (std::size_t i = 0; i < xs.size(); ++i) r.push_back(std::fabs(ys[i] - a - b * xs[i]));
        std::vector<double> sorted(r);
        const double mad = median_of(sorted);
        const double cut = std::max(ms_to_frames(rate, 2.0), 3.0 * 1.4826 * mad);
        for (std::size_t i = 0; i < xs.size(); ++i) use[i] = r[i] <= cut;
    }
    return true;
}

}  // namespace

std::vector<Target> grid_targets(const TempoEstimate& t, const BeatGrid& g, const std::vector<Onset>& ref, double rate,
                                 double frames) {
    std::vector<Target> out;
    double a = 0.0, b = 0.0;
    // The line's slope must agree with the Theil-Sen period within 3 sigma_P
    // (validated deviation c, 54fa0e7e2), else the tempo pass's grid stands.
    const double sigma_p = t.bpm > 0.0 ? t.sigma_bpm * t.period / t.bpm : 0.0;
    if (!t.session_grid && t.period > 0.0 && fit_grid_line(t, ref, rate, a, b) && b > 0.0 &&
        std::fabs(4.0 * b - t.period) <= 3.0 * sigma_p) {
        for (double s = std::ceil(-a / b); a + s * b < frames; s += 1.0) out.push_back({a + s * b, 1.0f});
        return out;
    }
    std::vector<double> beats = g.beats;
    if (!t.session_grid) {
        beats.clear();
        const double first = t.t0 - std::floor(t.t0 / t.period) * t.period;
        for (double x = first; x < frames; x += t.period) beats.push_back(x);
    }
    std::vector<double> d;
    for (double x : beats) {
        double best = 1e18;
        for (const Onset& o : ref)
            if (std::fabs(o.peak - x) < std::fabs(best)) best = o.peak - x;
        if (std::fabs(best) < ms_to_frames(rate, 30.0)) d.push_back(best);
    }
    const double bias = median_of(d);
    for (double x : beats)
        for (int q = 0; q < 4; ++q) {
            const double at = x + bias + q * t.period / 4.0;
            if (at >= 0.0 && at < frames) out.push_back({at, 1.0f});
        }
    return out;
}

std::vector<double> tight_beats(const TempoEstimate& t, const BeatGrid& g, double frames) {
    if (t.klass != TempoClass::click || !(t.period > 0.0)) return g.beats;
    std::vector<double> out;
    const double first = t.t0 - std::floor(t.t0 / t.period) * t.period;
    for (double x = first; x < frames; x += t.period) out.push_back(x);
    return out;
}

std::vector<Target> on_beat(const std::vector<Target>& t, const BeatGrid& g, double rate) {
    std::vector<Target> out;
    const double tol = ms_to_frames(rate, 20.0);
    for (const Target& x : t)
        if (near_beat(g.beats, x.at, tol) < g.beats.size()) out.push_back(x);
    return out;
}

bool swung(const std::vector<Onset>& on, const std::vector<double>& beats) {
    std::vector<double> pos, w;
    std::complex<double> acc(0.0, 0.0);
    double sum = 0.0;
    for (const Onset& o : on) {
        if (o.strength < kStrongOnset) continue;
        auto it = std::upper_bound(beats.begin(), beats.end(), o.peak);
        if (it == beats.begin() || it == beats.end()) continue;
        const double f = (o.peak - *(it - 1)) / (*it - *(it - 1));
        if (f < 0.4 || f > 0.72) continue;  // the off-beat eighth, not a sixteenth
        pos.push_back(f), w.push_back(o.strength);
        acc += double(o.strength) * std::polar(1.0, 2.0 * kPi * f);
        sum += o.strength;
    }
    if (pos.size() < 8 || !(sum > 0.0)) return false;
    return weighted_median(pos, w) > 0.54 && std::abs(acc) / sum > 0.6;
}

}  // namespace sonora::analyze::synctracks
