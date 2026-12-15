// SPDX-License-Identifier: GPL-3.0-or-later
#include "gr_curves.h"

#include <algorithm>
#include <cmath>

namespace sonora::analyze::guitar_rebuild {

api::RebuildCurve to_api_curve(const FineCurve& c) {
    api::RebuildCurve out;
    out.points_per_octave = kFinePerOctave;
    out.db.resize(c.db.size());
    for (std::size_t i = 0; i < c.db.size(); ++i)
        out.db[i] = std::min(api::kMaxRebuildCurveDb, std::max(-api::kMaxRebuildCurveDb, c.db[i]));
    return out;
}

std::vector<double> fine_deviation(const FineCurve& target, const FineCurve& current) {
    std::vector<double> d(target.db.size(), 0.0);
    for (std::size_t i = 0; i < d.size(); ++i) {
        if (!target.live[i]) continue;
        // The deviation is "none" below 150 Hz and "all" from there. A filter cannot
        // follow a step, so it comes in over 90-130 Hz, short of where it is judged.
        const double t = std::min(1.0, std::max(0.0, (target.hz[i] - 90.0) / 40.0));
        d[i] = (t * t * (3.0 - 2.0 * t)) * (target.db[i] - current.db[i]);
    }
    return d;
}

std::vector<double> bins_from_fine(const std::vector<double>& per_band, double rate) {
    std::vector<double> out(spectral_match::kBins, 0.0);
    const double bin_hz = rate / double(spectral_match::kFftSize);
    for (std::size_t k = 1; k < out.size(); ++k) {
        const double pos = kFinePerOctave * std::log2(double(k) * bin_hz / kFineLowHz);
        if (pos < 0.0 || pos > double(per_band.size() - 1)) continue;
        const std::size_t i = static_cast<std::size_t>(pos);
        const std::size_t j = std::min(per_band.size() - 1, i + 1);
        const double fr = pos - double(i);
        out[k] = per_band[i] * (1.0 - fr) + per_band[j] * fr;
    }
    return out;
}

std::vector<double> fine_from_bins(const std::vector<float>& gain, double rate) {
    const double bin_hz = rate / double(spectral_match::kFftSize);
    const double half = std::pow(2.0, 1.0 / (2.0 * kFinePerOctave));
    std::vector<double> out(fine_bands());
    for (std::size_t i = 0; i < out.size(); ++i) {
        const double f = fine_hz(i);
        const std::size_t a = static_cast<std::size_t>(std::ceil(f / half / bin_hz));
        const std::size_t b = std::min(gain.size() - 1, static_cast<std::size_t>(std::floor(f * half / bin_hz)));
        double s = 0.0;
        if (b >= a) {
            for (std::size_t k = a; k <= b; ++k) s += gain[k];
            out[i] = s / double(b - a + 1);
        } else {
            out[i] = gain[std::min(gain.size() - 1, static_cast<std::size_t>(std::llround(f / bin_hz)))];
        }
    }
    return out;
}

}  // namespace sonora::analyze::guitar_rebuild
