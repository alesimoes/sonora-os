// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/analyze/measure/mix_role_profiler.h"

#include <algorithm>
#include <cmath>

#include "measure_core.h"

namespace sonora::analyze::measure {

namespace {

using detail::Analysis;

constexpr double kEssentialDropLu = 1.0;
constexpr double kMediumDropLu = 0.3;
constexpr double kCosmeticDropLu = 0.1;
// The gated loudness resolves 0.1 LU (research note, section 1): half of it
// is noise, not a contribution.
constexpr double kNoDropLu = 0.05;
constexpr double kNotAvailableDb = -120.0;
constexpr double kSilentLufs = -150.0;

double db_of(double power) { return 10.0 * std::log10(std::max(power, 1e-30)); }

bool loud_enough(const Analysis& a, const char* who, std::string& error) {
    if (a.stats.lufs > kSilentLufs) return true;
    error = std::string(who) + ": silent (nothing passes the loudness gate)";
    return false;
}

bool analyze_all(const RoleProfileRequest& rq, Analysis& raw, Analysis& fin, Analysis& mix,
                 std::string& error) {
    if (rq.role.empty()) {
        error = "role_profile: role is empty";
        return false;
    }
    if (!rq.finished.audio.samples) {
        error = "role_profile: finished is required (no stored target set yet)";
        return false;
    }
    if (!detail::analyze(rq.raw, raw, error)) {
        error = "raw: " + error;
        return false;
    }
    if (!detail::analyze(rq.finished, fin, error)) {
        error = "finished: " + error;
        return false;
    }
    if (!detail::analyze(rq.mix, mix, error)) {
        error = "mix: " + error;
        return false;
    }
    if (raw.signal.sample_rate != fin.signal.sample_rate ||
        raw.signal.sample_rate != mix.signal.sample_rate) {
        error = "role_profile: raw, finished and mix differ in sample rate";
        return false;
    }
    return loud_enough(raw, "raw", error) && loud_enough(fin, "finished", error) &&
           loud_enough(mix, "mix", error);
}

// Equal total power: each curve is taken as a share of its own 20 Hz - 16 kHz
// power, so only the shape differs (research note, tone delta).
std::array<double, kGridBands> shape_gain(const Analysis& raw, const Analysis& fin) {
    double pr = 0.0, pf = 0.0;
    for (int i = 0; i < kGridBands; ++i) {
        pr += raw.spectrum.band_power[i];
        pf += fin.spectrum.band_power[i];
    }
    std::array<double, kGridBands> g{};
    for (int i = 0; i < kGridBands; ++i)
        g[i] = db_of(fin.spectrum.band_power[i] / std::max(pf, 1e-30)) -
               db_of(raw.spectrum.band_power[i] / std::max(pr, 1e-30));
    return g;
}

ScalarTarget scalar(double raw, double finished) { return {raw, finished, finished}; }

void fill_profile(const RoleProfileRequest& rq, const Analysis& raw, const Analysis& fin,
                  const Analysis& mix, MeasureReport& r) {
    detail::fill_measure(raw, rq.raw.source, r);
    r.kind = ReportKind::RoleProfile;
    r.role = rq.role;
    const double raw_re_mix = std::clamp(raw.stats.lufs - mix.stats.lufs, -100.0, 30.0);
    const double fin_re_mix = std::clamp(fin.stats.lufs - mix.stats.lufs, -100.0, 30.0);
    r.loudness.has_level_re_mix = true;
    r.loudness.level_re_mix_lu = raw_re_mix;
    detail::set_band_gains(r, shape_gain(raw, fin));
    detail::set_tone(r, raw.spectrum, fin.spectrum, true);
    r.role_targets.level_re_mix_lu = scalar(raw_re_mix, fin_re_mix);
    r.role_targets.crest400_db = scalar(raw.stats.crest400_db, fin.stats.crest400_db);
    r.role_targets.lra_lu = scalar(raw.stats.lra_lu, fin.stats.lra_lu);
    r.role_targets.correlation = scalar(raw.stats.correlation, fin.stats.correlation);
}

bool add_path(const PathProbe& probe, const Analysis& fin, MeasureReport& r, std::string& error) {
    Analysis without;
    if (probe.name.empty()) {
        error = "path: name is empty";
        return false;
    }
    if (!detail::analyze(probe.without, without, error)) {
        error = "path " + probe.name + ": " + error;
        return false;
    }
    if (without.signal.sample_rate != fin.signal.sample_rate) {
        error = "path " + probe.name + ": sample rate differs from the finished strip";
        return false;
    }
    if (!loud_enough(without, "path without", error)) return false;
    PathContribution c;
    c.name = probe.name;
    c.stem_drop_lu = std::clamp(fin.stats.lufs - without.stats.lufs, -60.0, 60.0);
    c.priority = priority_of_drop(c.stem_drop_lu);
    c.estimated = true;
    const double p_with = std::pow(10.0, fin.stats.lufs / 10.0);
    const double p_without = std::pow(10.0, without.stats.lufs / 10.0);
    const double added = p_with - p_without;
    c.level_re_stem_db = (c.stem_drop_lu > kNoDropLu && added > 0.0)
                             ? std::clamp(db_of(added / p_with), kNotAvailableDb, 60.0)
                             : kNotAvailableDb;
    r.paths.push_back(c);
    return true;
}

}  // namespace

PathPriority priority_of_drop(double drop) {
    if (drop >= kEssentialDropLu) return PathPriority::Essential;
    if (drop >= kMediumDropLu) return PathPriority::Medium;
    if (drop >= kCosmeticDropLu) return PathPriority::Cosmetic;
    return PathPriority::None;
}

bool MixRoleProfiler::profile(const RoleProfileRequest& request, MeasureReport& out,
                              std::string& error) {
    return profile_with_paths(request, {}, out, error);
}

bool MixRoleProfiler::profile_with_paths(const RoleProfileRequest& request,
                                         const std::vector<PathProbe>& probes,
                                         MeasureReport& out, std::string& error) {
    Analysis raw, fin, mix;
    if (!analyze_all(request, raw, fin, mix, error)) return false;
    MeasureReport r;
    fill_profile(request, raw, fin, mix, r);
    for (const PathProbe& p : probes)
        if (!add_path(p, fin, r, error)) return false;
    out = std::move(r);
    return true;
}

}  // namespace sonora::analyze::measure
