// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/spectral_match/match_loop.h"

#include <algorithm>
#include <cmath>

namespace sonora::spectral_match {
namespace {

constexpr double kDeadBelowPeakDb = 60.0;  // no signal there to match

}  // namespace

PassResult update_curve(GainCurve& g, const std::vector<double>& target_power, const std::vector<double>& measured_power,
                        const LoopSettings& s) {
    PassResult r;
    if (target_power.size() != kBins || measured_power.size() != kBins || g.gain_db.size() != kBins) return r;
    const std::vector<double> t = smoothed_db(target_power, g.sample_rate, s.octave_fraction);
    const std::vector<double> m = smoothed_db(measured_power, g.sample_rate, s.octave_fraction);
    const double bin_hz = g.bin_hz();
    const std::size_t lo = static_cast<std::size_t>(std::ceil(kMatchLowHz / bin_hz));
    const std::size_t hi = std::min(kBins - 1, static_cast<std::size_t>(std::floor(kMatchHighHz / bin_hz)));
    double peak = -1e9;
    for (std::size_t k = lo; k <= hi; ++k) peak = std::max(peak, m[k]);
    // Level alignment: the power-weighted mean difference is not the filter's to chase.
    double wsum = 0.0, dsum = 0.0;
    for (std::size_t k = lo; k <= hi; ++k) {
        if (m[k] < peak - kDeadBelowPeakDb) continue;
        const double w = measured_power[k];
        wsum += w;
        dsum += w * (t[k] - m[k]);
    }
    const double offset = wsum > 0.0 ? dsum / wsum : 0.0;
    for (std::size_t k = lo; k <= hi; ++k) {
        if (m[k] < peak - kDeadBelowPeakDb) continue;
        const double err = t[k] - m[k] - offset;
        if (std::fabs(err) > r.max_error_db) {
            r.max_error_db = std::fabs(err);
            r.worst_hz = double(k) * bin_hz;
        }
    }
    r.within = r.max_error_db <= s.tolerance_db;
    if (r.within) return r;  // done: the curve that got here stays as it is
    for (std::size_t k = lo; k <= hi; ++k) {
        if (m[k] < peak - kDeadBelowPeakDb) continue;
        g.gain_db[k] += static_cast<float>(s.step * (t[k] - m[k] - offset));
    }
    r.clamped = clamp_curve(g);
    return r;
}

}  // namespace sonora::spectral_match
