// SPDX-License-Identifier: GPL-3.0-or-later
#include "gr_wide.h"

#include <algorithm>
#include <cmath>

#include "sonora/spectral_match/gain_curve.h"

namespace sonora::analyze::guitar_rebuild {
namespace {

// Position of `f` on a 1/96-octave grid starting at `low_hz`, in bands.
double grid_pos(double f, double low_hz) { return kFinePerOctave * std::log2(f / low_hz); }

double read_at(const std::vector<double>& v, double pos) {
    if (v.empty()) return 0.0;
    if (pos <= 0.0) return v.front();
    if (pos >= double(v.size() - 1)) return v.back();
    const std::size_t i = static_cast<std::size_t>(pos);
    const double fr = pos - double(i);
    return v[i] * (1.0 - fr) + v[i + 1] * fr;
}

}  // namespace

bool measure_wide(const StereoBuffer& in, bool weight_side, FineCurve& out, std::string& error) {
    // One band past 16 kHz so the grid's last point is at or above it: on a
    // 1/96-octave grid from 25 Hz, 16 kHz itself falls between 15896 and 16012 Hz.
    return measure_curve(in, weight_side, kWideLowHz, kWideHighHz * std::pow(2.0, 1.0 / kFinePerOctave), out, error);
}

FineCurve wide_target(const FineCurve& ref, const FineCurve& cur) {
    FineCurve t = ref;
    const std::size_t n = std::min(ref.db.size(), cur.db.size());
    t.db.resize(n);
    t.hz.resize(n);
    t.live.assign(n, 1);
    if (n == 0) return t;
    const double ref_top = *std::max_element(ref.db.begin(), ref.db.begin() + std::ptrdiff_t(n));
    const double cur_top = *std::max_element(cur.db.begin(), cur.db.begin() + std::ptrdiff_t(n));
    for (std::size_t i = 0; i < n; ++i) {
        if (ref.db[i] < ref_top - kWideFloorDb || cur.db[i] < cur_top - kWideFloorDb) {
            t.db[i] = cur.db[i];
            t.live[i] = 0;
        }
    }
    return t;
}

std::vector<double> wide_deviation(const FineCurve& target, const FineCurve& current) {
    std::vector<double> d(target.db.size(), 0.0);
    for (std::size_t i = 0; i < d.size() && i < current.db.size(); ++i)
        if (target.live[i]) d[i] = target.db[i] - current.db[i];
    return d;
}

std::vector<std::pair<double, double>> wide_floor_runs(const FineCurve& t) {
    std::vector<std::pair<double, double>> runs;
    for (std::size_t i = 0; i < t.live.size(); ++i) {
        if (t.live[i]) continue;
        std::size_t e = i;
        while (e + 1 < t.live.size() && !t.live[e + 1]) ++e;
        runs.emplace_back(t.hz[i], t.hz[e]);
        i = e;
    }
    return runs;
}

std::vector<double> bins_from_curve(const std::vector<double>& hz, const std::vector<double>& per_band, double rate) {
    std::vector<double> out(spectral_match::kBins, 0.0);
    if (hz.empty() || per_band.size() != hz.size()) return out;
    const double bin_hz = rate / double(spectral_match::kFftSize);
    const double lo = hz.front(), hi = hz.back();
    for (std::size_t k = 1; k < out.size(); ++k) {
        const double f = double(k) * bin_hz;
        const double v = read_at(per_band, grid_pos(f, lo));
        // Outside the grid: the edge value fading out (smoothstep) over half an octave.
        double oct = 0.0;
        if (f < lo) oct = std::log2(lo / f);
        else if (f > hi) oct = std::log2(f / hi);
        const double t = std::max(0.0, 1.0 - oct / kWideEdgeOctaves);
        out[k] = v * t * t * (3.0 - 2.0 * t);
    }
    return out;
}

FineCurve to_display_grid(const FineCurve& c) {
    FineCurve o = c;
    const std::size_t n = fine_bands();
    o.hz.resize(n);
    o.db.resize(n);
    o.noise_db.assign(n, 0.0);
    std::vector<double> live_d(c.live.begin(), c.live.end());
    if (!c.live.empty()) o.live.resize(n);
    const double low = c.hz.empty() ? kFineLowHz : c.hz.front();
    for (std::size_t i = 0; i < n; ++i) {
        const double f = fine_hz(i);
        const double pos = grid_pos(f, low);
        o.hz[i] = f;
        o.db[i] = read_at(c.db, pos);
        if (!c.noise_db.empty()) o.noise_db[i] = read_at(c.noise_db, pos);
        if (!c.live.empty()) o.live[i] = read_at(live_d, pos) > 0.5 ? 1 : 0;
    }
    return o;
}

}  // namespace sonora::analyze::guitar_rebuild
