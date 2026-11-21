// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the Master Assistant measures before it proposes anything
// (ADR-0318 §3): the ADR-0046 mix measures plus 1/3-octave bands, their
// deviation from the target curve, the mono-sum loss per band, the low-end
// side energy and the gain reduction on the quiet excerpt. A band the file
// cannot hold (its rate is too low) is invalid, never zero. Offline only.
#pragma once

#include <array>
#include <cmath>
#include <string>

#include "sonora/analyze/master_target.h"
#include "sonora/analyze/mix_analysis.h"

namespace sonora::analyze {

struct MasterDiagnosis {
    double integrated_lufs = -200.0;
    double max_short_term_lufs = -200.0;
    double loudness_range_lu = 0.0;
    double true_peak_dbtp = -200.0;
    double crest_db = 0.0;  // sample peak over RMS
    double plr_db = 0.0;
    double correlation = 1.0;
    double low_side_db = -120.0;  // side energy below ~120 Hz, relative to mid
    double quiet_gr_db = 0.0;     // after a chain; 0 for the untreated mix
    std::array<double, kThirdOctaveBands> band_db{};
    std::array<double, kThirdOctaveBands> deviation_db{};  // measured shape minus target
    std::array<double, kThirdOctaveBands> mono_loss_db{};  // L+R sum vs stereo power, >= 0
    std::array<bool, kThirdOctaveBands> band_valid{};
};

// The ADR-0046 scalars carried over; the bands are the S2 analysis's.
inline MasterDiagnosis diagnosis_from_mix(const MixAnalysis& m) noexcept {
    MasterDiagnosis d;
    d.integrated_lufs = m.integrated_lufs;
    d.max_short_term_lufs = m.max_short_term_lufs;
    d.loudness_range_lu = m.loudness_range_lu;
    d.true_peak_dbtp = m.true_peak_dbtp;
    d.crest_db = m.crest_db;
    d.plr_db = m.plr_db;
    d.correlation = m.correlation;
    return d;
}

// "Fix in the mix" (ADR-0318 §1): a problem the master chain cannot fix
// without harm. One valid band more than 6 dB off, side louder than mid in
// the low end, or negative correlation.
constexpr double kFixInMixBandDb = 6.0;

inline bool needs_fix_in_mix(const MasterDiagnosis& d, std::string& reason) {
    for (int i = 0; i < kThirdOctaveBands; ++i)
        if (d.band_valid[i] && std::fabs(d.deviation_db[i]) > kFixInMixBandDb) {
            reason = "band " + std::to_string(static_cast<int>(kThirdOctaveHz[i])) + " Hz is more than 6 dB off";
            return true;
        }
    if (d.low_side_db > 0.0) {
        reason = "low-end side is louder than mid";
        return true;
    }
    if (d.correlation < 0.0) {
        reason = "stereo correlation is negative";
        return true;
    }
    return false;
}

// ---- JSON --------------------------------------------------------------

namespace master_detail {

inline json::Value band_array(const std::array<double, kThirdOctaveBands>& v,
                              const std::array<bool, kThirdOctaveBands>& valid) {
    json::Value a = json::Value::array();
    for (int i = 0; i < kThirdOctaveBands; ++i)
        a.push(valid[i] ? tonematch_json::num(v[i]) : json::Value::null());
    return a;
}

// null = invalid band; every array is exactly kThirdOctaveBands long.
inline bool read_bands(const json::Value& o, const char* key, std::array<double, kThirdOctaveBands>& v,
                       std::array<bool, kThirdOctaveBands>& valid, std::string& error) {
    const json::Value* a = o.find(key);
    if (!a || !a->is_array() || a->items().size() != static_cast<std::size_t>(kThirdOctaveBands)) {
        error = std::string("master diagnosis: '") + key + "' is not an array of 27 bands";
        return false;
    }
    for (int i = 0; i < kThirdOctaveBands; ++i) {
        const json::Value& x = a->items()[static_cast<std::size_t>(i)];
        if (x.is_null()) {
            v[i] = 0.0;
            valid[i] = false;
            continue;
        }
        double d = 0.0;
        if (!x.is_number() || !x.to_double(d) || !std::isfinite(d)) {
            error = std::string("master diagnosis: '") + key + "' holds a non-finite band";
            return false;
        }
        v[i] = d;
        valid[i] = true;
    }
    return true;
}

}  // namespace master_detail

inline json::Value master_diagnosis_json(const MasterDiagnosis& d) {
    using tonematch_json::num;
    json::Value o = json::Value::object();
    o.set("integrated_lufs", num(d.integrated_lufs));
    o.set("max_short_term_lufs", num(d.max_short_term_lufs));
    o.set("loudness_range_lu", num(d.loudness_range_lu));
    o.set("true_peak_dbtp", num(d.true_peak_dbtp));
    o.set("crest_db", num(d.crest_db));
    o.set("plr_db", num(d.plr_db));
    o.set("correlation", num(d.correlation));
    o.set("low_side_db", num(d.low_side_db));
    o.set("quiet_gr_db", num(d.quiet_gr_db));
    o.set("band_db", master_detail::band_array(d.band_db, d.band_valid));
    o.set("deviation_db", master_detail::band_array(d.deviation_db, d.band_valid));
    o.set("mono_loss_db", master_detail::band_array(d.mono_loss_db, d.band_valid));
    return o;
}

inline bool parse_master_diagnosis(const json::Value& o, MasterDiagnosis& out, std::string& error) {
    namespace tj = tonematch_json;
    constexpr const char* kDoc = "master diagnosis";
    MasterDiagnosis d;
    if (!tj::keys_ok(o,
                     {"integrated_lufs", "max_short_term_lufs", "loudness_range_lu", "true_peak_dbtp", "crest_db",
                      "plr_db", "correlation", "low_side_db", "quiet_gr_db", "band_db", "deviation_db",
                      "mono_loss_db"},
                     {"integrated_lufs", "max_short_term_lufs", "loudness_range_lu", "true_peak_dbtp", "crest_db",
                      "plr_db", "correlation", "low_side_db", "quiet_gr_db", "band_db", "deviation_db",
                      "mono_loss_db"},
                     kDoc, error) ||
        !tj::read_double(o, "integrated_lufs", d.integrated_lufs, kDoc, error) ||
        !tj::read_double(o, "max_short_term_lufs", d.max_short_term_lufs, kDoc, error) ||
        !tj::read_double(o, "loudness_range_lu", d.loudness_range_lu, kDoc, error) ||
        !tj::read_double(o, "true_peak_dbtp", d.true_peak_dbtp, kDoc, error) ||
        !tj::read_double(o, "crest_db", d.crest_db, kDoc, error) ||
        !tj::read_double(o, "plr_db", d.plr_db, kDoc, error) ||
        !tj::read_double(o, "correlation", d.correlation, kDoc, error) ||
        !tj::read_double(o, "low_side_db", d.low_side_db, kDoc, error) ||
        !tj::read_double(o, "quiet_gr_db", d.quiet_gr_db, kDoc, error))
        return false;
    // The first array sets which bands are valid; the others must agree.
    std::array<bool, kThirdOctaveBands> v2{}, v3{};
    if (!master_detail::read_bands(o, "band_db", d.band_db, d.band_valid, error) ||
        !master_detail::read_bands(o, "deviation_db", d.deviation_db, v2, error) ||
        !master_detail::read_bands(o, "mono_loss_db", d.mono_loss_db, v3, error))
        return false;
    if (v2 != d.band_valid || v3 != d.band_valid) {
        error = "master diagnosis: band arrays disagree on which bands are valid";
        return false;
    }
    out = d;
    return true;
}

}  // namespace sonora::analyze
