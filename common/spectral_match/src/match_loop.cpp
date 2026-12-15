// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/spectral_match/match_loop.h"

#include <algorithm>
#include <cmath>

namespace sonora::spectral_match {

LineMask match_lines(const std::vector<double>& source_power, double sample_rate, const LoopSettings& s) {
    LineMask m;
    if (source_power.size() != kBins) return m;
    const double bin_hz = sample_rate / double(kFftSize);
    m.lo = std::max<std::size_t>(1, static_cast<std::size_t>(std::ceil(s.low_hz / bin_hz)));
    m.hi = std::min(kBins - 1, static_cast<std::size_t>(std::floor(std::min(s.high_hz, 0.5 * sample_rate) / bin_hz)));
    m.live.assign(kBins, 0);
    if (m.hi < m.lo) return m;
    const std::vector<double> db = smoothed_db(source_power, sample_rate, s.octave_fraction);
    double peak = -1e9;
    for (std::size_t k = m.lo; k <= m.hi; ++k) peak = std::max(peak, db[k]);
    for (std::size_t k = m.lo; k <= m.hi; ++k) m.live[k] = db[k] >= peak - s.floor_below_peak_db ? 1 : 0;
    return m;
}

std::vector<std::pair<double, double>> floor_runs(const LineMask& m, double sample_rate) {
    std::vector<std::pair<double, double>> runs;
    if (m.live.size() != kBins || m.hi < m.lo) return runs;
    const double bin_hz = sample_rate / double(kFftSize);
    for (std::size_t k = m.lo; k <= m.hi; ++k) {
        if (m.live[k]) continue;
        std::size_t e = k;
        while (e + 1 <= m.hi && !m.live[e + 1]) ++e;
        runs.emplace_back(double(k) * bin_hz, double(e) * bin_hz);
        k = e;
    }
    return runs;
}

namespace {

constexpr double kEdgeFadeOctaves = 1.0 / 3.0;

// Lines the loop does not match follow the curve's own level, so "flat" means
// flat against the matched lines, not a step against them as the curve moves:
// a line under the floor takes the level; past the range ends the edge gain
// fades to the level over a third of an octave. Without this the gain outside
// stayed at 0 dB while the curve inside moved, a step the 1/96-octave measure
// at the range end reads half of (3.7 dB at 16 kHz in the full-range gate).
void hold_unmatched(GainCurve& g, const LineMask& mask) {
    double sum = 0.0;
    std::size_t n = 0;
    for (std::size_t k = mask.lo; k <= mask.hi; ++k)
        if (mask.live[k]) sum += g.gain_db[k], ++n;
    if (n == 0) return;
    const double lvl = sum / double(n);
    const double bin_hz = g.bin_hz();
    for (std::size_t k = mask.lo; k <= mask.hi; ++k)
        if (!mask.live[k]) g.gain_db[k] = static_cast<float>(lvl);
    auto fade = [&](std::size_t k, std::size_t edge) {
        const double oct = std::fabs(std::log2(double(k) / double(edge)));
        const double x = std::min(1.0, oct / kEdgeFadeOctaves);
        const double w = x * x * (3.0 - 2.0 * x);
        return static_cast<float>(double(g.gain_db[edge]) * (1.0 - w) + lvl * w);
    };
    for (std::size_t k = 1; k < mask.lo; ++k) g.gain_db[k] = fade(k, mask.lo);
    g.gain_db[0] = g.gain_db[mask.lo > 1 ? 1 : mask.lo];
    for (std::size_t k = mask.hi + 1; k < kBins; ++k) g.gain_db[k] = fade(k, mask.hi);
    clamp_curve(g);
}

}  // namespace

PassResult update_curve(GainCurve& g, const std::vector<double>& target_power, const std::vector<double>& measured_power,
                        const LoopSettings& s, const LineMask& mask) {
    PassResult r;
    if (target_power.size() != kBins || measured_power.size() != kBins || g.gain_db.size() != kBins || mask.live.size() != kBins)
        return r;
    const std::vector<double> t = smoothed_db(target_power, g.sample_rate, s.octave_fraction);
    const std::vector<double> m = smoothed_db(measured_power, g.sample_rate, s.octave_fraction);
    const double bin_hz = g.bin_hz();
    // Level alignment: the power-weighted mean difference is not the filter's to
    // chase. A line held at a limit and asking past it cannot follow, so it must
    // not set the level: counted in, a band of capped lines (+20 dB asked over
    // 1300-1500 Hz, with +12 dB of it given and the power that brings) pulls the
    // whole curve down after it and leaves every other line off by the share.
    auto level = [&](double first) {
        double wsum = 0.0, dsum = 0.0;
        for (std::size_t k = mask.lo; k <= mask.hi; ++k) {
            if (!mask.live[k]) continue;
            const double d = t[k] - m[k];
            const bool held = (g.gain_db[k] >= float(kMaxGainDb) && d - first > 0.0) || (g.gain_db[k] <= float(kMinGainDb) && d - first < 0.0);
            if (held) continue;
            wsum += measured_power[k];
            dsum += measured_power[k] * d;
        }
        return wsum > 0.0 ? dsum / wsum : 0.0;
    };
    const double offset = level(level(0.0));
    for (std::size_t k = mask.lo; k <= mask.hi; ++k) {
        if (!mask.live[k]) continue;
        const double err = t[k] - m[k] - offset;
        if (std::fabs(err) > r.max_error_db) {
            r.max_error_db = std::fabs(err);
            r.worst_hz = double(k) * bin_hz;
        }
        // What this line would need with the filter unbounded: the gain it has
        // plus all that is still missing (not the step's fraction).
        const double want = double(g.gain_db[k]) + err;
        if (want > kMaxGainDb || want < kMinGainDb) r.capped.push_back({double(k) * bin_hz, want, double(g.gain_db[k])});
    }
    r.within = r.max_error_db <= s.tolerance_db;
    if (r.within) return r;  // done: the curve that got here stays as it is
    // The update moves shape, never level: its mean over the lines that can still
    // move is taken out. Otherwise a band asking past +12 dB is "reached" by the
    // whole curve sinking under it, the cap is never seen, and the level the
    // caller holds (loudness) is undone every pass.
    std::vector<double> inc(kBins, 0.0);
    double isum = 0.0;
    std::size_t in = 0;
    for (std::size_t k = mask.lo; k <= mask.hi; ++k) {
        if (!mask.live[k]) continue;
        const double d = s.step * (t[k] - m[k] - offset);
        const double moved = std::min(kMaxGainDb, std::max(kMinGainDb, double(g.gain_db[k]) + d)) - double(g.gain_db[k]);
        inc[k] = d;
        if (std::fabs(moved - d) < 1e-9) isum += d, ++in;
    }
    const double shift = in > 0 ? isum / double(in) : 0.0;
    for (std::size_t k = mask.lo; k <= mask.hi; ++k)
        if (mask.live[k]) g.gain_db[k] += static_cast<float>(inc[k] - shift);
    r.clamped = clamp_curve(g);
    hold_unmatched(g, mask);
    return r;
}

PassResult update_curve(GainCurve& g, const std::vector<double>& target_power, const std::vector<double>& measured_power,
                        const LoopSettings& s) {
    return update_curve(g, target_power, measured_power, s, match_lines(measured_power, g.sample_rate, s));
}

}  // namespace sonora::spectral_match
