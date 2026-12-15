// SPDX-License-Identifier: GPL-3.0-or-later
#include "gr_fine_report.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace sonora::analyze::guitar_rebuild {
namespace {

std::string num(double v) {
    char b[40];
    std::snprintf(b, sizeof b, "%.6g", v);
    return b;
}

double median(std::vector<double> v) {
    if (v.empty()) return 0.0;
    std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2), v.end());
    return v[v.size() / 2];
}

double noise_at(const FineCurve& c, double hz) {
    for (std::size_t i = 0; i < c.hz.size(); ++i)
        if (c.hz[i] >= hz) return c.noise_db[i];
    return c.noise_db.empty() ? 0.0 : c.noise_db.back();
}

}  // namespace

std::string fine_report_to_json(const FineReport& f, const CriteriaResult& criteria) {
    std::string o = std::string("{\"schema\":\"") + kFineSchema + "\"";
    o += ",\"resolution\":{\"bands_per_octave\":" + std::to_string(kFinePerOctave) + ",\"fft\":" + std::to_string(kFineFft) +
         ",\"bin_hz\":" + num(kFineBinHz) + ",\"bands\":" + std::to_string(f.target.hz.size()) +
         ",\"first_hz\":" + num(kFineLowHz) + ",\"last_hz\":" + num(kFineHighHz) +
         ",\"whole_bin_per_band_from_hz\":" + num(kFineBinHz / (std::pow(2.0, 1.0 / kFinePerOctave) - 1.0)) +
         ",\"reference_frames\":" + std::to_string(f.reference.frames) + ",\"guitar_frames\":" + std::to_string(f.current.frames) +
         ",\"noise_db_median\":" + num(median(f.reference.noise_db)) + ",\"noise_db_at_150hz\":" + num(noise_at(f.reference, 150.0)) +
         ",\"noise_db_at_1khz\":" + num(noise_at(f.reference, 1000.0)) + ",\"smoothing_bands\":" + std::to_string(2 * kFineSmoothHalf + 1) +
         ",\"tolerance_db\":" + num(kFineTolDb) + "}";
    o += ",\"eq_limits\":{\"plugin_max_q\":" + num(kPluginMaxQ) + ",\"plugin_min_bell_octaves\":" + num(kPluginMinBellOctaves) +
         ",\"contract_max_q\":10,\"bells_per_insert\":" + std::to_string(kBellsPerInsert) + ",\"max_bells\":" + std::to_string(kFineMaxBells) + "}";
    o += ",\"loop\":{\"rounds\":" + std::to_string(f.rounds_run) + ",\"renders\":" + std::to_string(f.renders) +
         ",\"criteria_met\":" + (criteria.met ? "true" : "false") + ",\"misses\":[";
    for (std::size_t i = 0; i < criteria.failures.size(); ++i) o += (i ? ",\"" : "\"") + criteria.failures[i] + "\"";
    o += "]}";
    o += ",\"bells\":[";
    for (std::size_t i = 0; i < f.eq.bells.size(); ++i) {
        const auto& b = f.eq.bells[i];
        o += std::string(i ? "," : "") + "{\"insert\":" + std::to_string(i / kBellsPerInsert) + ",\"freq_hz\":" + num(b.freq_hz) +
             ",\"gain_db\":" + num(b.gain_db) + ",\"q\":" + num(b.q) + "}";
    }
    o += "],\"residual\":{\"max_smoothed_db\":" + num(f.eq.max_smoothed_db) + ",\"max_raw_db\":" + num(f.eq.max_raw_db) +
         ",\"worst_hz\":" + num(f.eq.worst_hz) + ",\"raw_runs_over_tolerance\":" + std::to_string(f.eq.unresolved_runs) +
         ",\"narrowest_run_octaves\":" + num(f.eq.unresolved_min_octaves) +
         ",\"needs_matching_filter\":" + (f.eq.unresolved_min_octaves > 0.0 && f.eq.unresolved_min_octaves < kPluginMinBellOctaves ? "true" : "false") + "}";
    o += ",\"curve_columns\":[\"hz\",\"reference_db\",\"guitar_db\",\"target_db\",\"rendered_db\",\"residual_db\"],\"curve\":[";
    for (std::size_t i = 0; i < f.target.hz.size(); ++i)
        o += std::string(i ? "," : "") + "[" + num(f.target.hz[i]) + "," + num(f.reference.db[i]) + "," + num(f.current.db[i]) + "," +
             num(f.target.db[i]) + "," + num(f.rendered.db[i]) + "," + num(f.eq.residual_db[i]) + "]";
    o += "]}";
    return o;
}

}  // namespace sonora::analyze::guitar_rebuild
