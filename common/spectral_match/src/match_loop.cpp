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

PassResult update_curve(GainCurve& g, const std::vector<double>& target_power, const std::vector<double>& measured_power,
                        const LoopSettings& s, const LineMask& mask) {
    PassResult r;
    if (target_power.size() != kBins || measured_power.size() != kBins || g.gain_db.size() != kBins || mask.live.size() != kBins)
        return r;
    const std::vector<double> t = smoothed_db(target_power, g.sample_rate, s.octave_fraction);
    const std::vector<double> m = smoothed_db(measured_power, g.sample_rate, s.octave_fraction);
    const double bin_hz = g.bin_hz();
    // Level alignment: the power-weighted mean difference is not the filter's to chase.
    double wsum = 0.0, dsum = 0.0;
    for (std::size_t k = mask.lo; k <= mask.hi; ++k) {
        if (!mask.live[k]) continue;
        const double w = measured_power[k];
        wsum += w;
        dsum += w * (t[k] - m[k]);
    }
    const double offset = wsum > 0.0 ? dsum / wsum : 0.0;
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
    for (std::size_t k = mask.lo; k <= mask.hi; ++k) {
        if (!mask.live[k]) continue;
        g.gain_db[k] += static_cast<float>(s.step * (t[k] - m[k] - offset));
    }
    r.clamped = clamp_curve(g);
    return r;
}

PassResult update_curve(GainCurve& g, const std::vector<double>& target_power, const std::vector<double>& measured_power,
                        const LoopSettings& s) {
    return update_curve(g, target_power, measured_power, s, match_lines(measured_power, g.sample_rate, s));
}

}  // namespace sonora::spectral_match
