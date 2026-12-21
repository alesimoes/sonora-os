// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/analyze/stored_target_profiler.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "sonora/analyze/measure/measure_grid.h"
#include "sonora/analyze/measure/spectral_measurer.h"

namespace sonora::analyze {

namespace {

using namespace measure;

constexpr double kFloor = 1e-30;
constexpr double kGainLimitDb = 60.0;
constexpr double kSilentLufs = -150.0;

double db_of(double power) { return 10.0 * std::log10(std::max(power, kFloor)); }

// Power of the grid centres inside a broad band, as the measurer sums them.
std::array<double, kToneBandCount> tone_power(const std::array<double, kGridBands>& p) {
    std::array<double, kToneBandCount> t{};
    for (int i = 0; i < kGridBands; ++i) {
        const double c = grid_center_hz(i);
        for (std::size_t b = 0; b < kToneBandCount; ++b)
            if (c >= kToneBands[b].lo_hz && c < kToneBands[b].hi_hz) t[b] += p[i];
    }
    return t;
}

std::array<double, kToneBandCount> shares_db(const std::array<double, kGridBands>& p) {
    const auto t = tone_power(p);
    double total = 0.0;
    for (double v : t) total += v;
    std::array<double, kToneBandCount> d{};
    for (std::size_t b = 0; b < kToneBandCount; ++b) d[b] = db_of(t[b] / std::max(total, kFloor));
    return d;
}

}  // namespace

double StoredTargetProfiler::target_db_at(double hz) const {
    if (hz <= target_.front().hz) return target_.front().gain_db;
    if (hz >= target_.back().hz) return target_.back().gain_db;
    std::size_t i = 1;
    while (target_[i].hz < hz) ++i;
    const double a = std::log(target_[i - 1].hz), b = std::log(target_[i].hz);
    const double f = (std::log(hz) - a) / (b - a);
    return target_[i - 1].gain_db + f * (target_[i].gain_db - target_[i - 1].gain_db);
}

bool StoredTargetProfiler::profile(const RoleProfileRequest& request, MeasureReport& out,
                                   std::string& error) {
    if (request.role.empty()) {
        error = "role_profile: role is empty";
        return false;
    }
    if (target_.size() < 2) {
        error = "role_profile: the profile has no spectrum target";
        return false;
    }
    SpectralMeasurer measurer;
    MeasureReport r;
    if (!measurer.measure(request.raw, r, error)) return false;
    // Digital silence (or a failed render) has a flat spectrum that the
    // equal-power comparison would turn into a bias: refuse it, as
    // MixRoleProfiler does.
    // (!(x > floor) also catches NaN, which every comparison lets through.)
    if (!std::isfinite(r.loudness.integrated_lufs) || !(r.loudness.integrated_lufs > kSilentLufs)) {
        error = "role_profile: the stem is silent (nothing passes the loudness gate)";
        return false;
    }
    if (r.bands.size() != static_cast<std::size_t>(kGridBands)) {
        error = "role_profile: unexpected band count";
        return false;
    }
    for (const Band& b : r.bands) {
        if (!std::isfinite(b.level_db)) {
            error = "role_profile: the measurement is not finite";
            return false;
        }
    }
    std::array<double, kGridBands> have{}, want{};
    double sum_have = 0.0, sum_want = 0.0;
    for (int i = 0; i < kGridBands; ++i) {
        have[i] = std::pow(10.0, r.bands[i].level_db / 10.0);
        want[i] = std::pow(10.0, target_db_at(grid_center_hz(i)) / 10.0);
        sum_have += have[i];
        sum_want += want[i];
    }
    const double offset = db_of(sum_have) - db_of(sum_want);   // equal total power
    for (int i = 0; i < kGridBands; ++i) {
        Band& b = r.bands[i];
        double g = std::clamp(target_db_at(grid_center_hz(i)) + offset - b.level_db, -kGainLimitDb,
                              kGainLimitDb);
        if (b.cut_here && g > 0.0) g = 0.0;
        b.gain_db = g;
        b.target_db = std::clamp(b.level_db + g, -200.0, 200.0);
    }
    const auto mine = shares_db(have), goal = shares_db(want);
    const double loudest = *std::max_element(mine.begin(), mine.end());
    r.tone.clear();
    for (std::size_t b = 0; b < kToneBandCount; ++b) {
        ToneBand t;
        t.name = kToneBands[b].name;
        t.delta_db = std::clamp(goal[b] - mine[b], -200.0, 200.0);
        t.target_db = t.delta_db;
        t.cut_here = mine[b] < loudest - kCutHereBelowStrongestDb;
        if (t.cut_here) {
            t.delta_db = std::min(t.delta_db, 0.0);
            t.target_db = std::min(t.target_db, 0.0);
        }
        r.tone.push_back(t);
    }
    r.kind = ReportKind::RoleProfile;
    r.role = request.role;
    // The stem is the only signal: the role-wide scalars have no finished
    // render to differ from, so each reads "as measured".
    const auto same = [](double v) { return ScalarTarget{v, v, v}; };
    r.role_targets.level_re_mix_lu = same(0.0);
    r.role_targets.crest400_db = same(r.loudness.crest400_db);
    r.role_targets.lra_lu = same(r.loudness.lra_lu);
    r.role_targets.correlation = same(r.stereo.correlation);
    out = std::move(r);
    return true;
}

}  // namespace sonora::analyze
