// SPDX-License-Identifier: GPL-3.0-or-later
//
// Vocal Glue, panel Seat (ADR-0312 §2): the measured relations between a
// vocal and the bed (every other track), on a loudness-normalised 48 kHz
// render of the analysed region, and the tolerances that judge them. Each
// field carries its own validity: a value the pass could not measure (no
// reverb send yet, no sibilant frame) is never judged and never a silent
// zero. Offline only; allocates.
#pragma once

#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "sonora/analyze/chain_proposal.h"
#include "sonora/analyze/tonematch_json.h"

namespace sonora::analyze {

constexpr int kVocalSeatFeaturesSchema = 1;

struct SeatValue {
    double value = 0.0;
    bool valid = false;
};

// The plan's Seat metric, one field per row (ADR-0312 §2 table).
struct VocalSeatFeatures {
    SeatValue vocal_to_bed_lu;      // median short-term loudness diff, voiced frames
    SeatValue level_iqr_lu;         // IQR of the vocal's short-term loudness
    SeatValue masking_loss_db;      // ERB partial loudness loss, 1-5 kHz
    SeatValue tonal_rms_db;         // 1/3-oct spectrum vs target, 100 Hz-12 kHz
    SeatValue sibilance_db;         // 5-10 kHz peak-to-median, sibilant frames
    SeatValue crest_db;             // crest factor of the vocal
    SeatValue direct_to_reverb_db;  // send return energy
    SeatValue reverb_rt60_s;
    SeatValue ducking_db;           // bed gain reduction while the vocal is active
};

// Green bands of the plan's table. A target with a +- tolerance is judged by
// |value - target|; a ceiling by its excess over the ceiling (0 inside); a
// range by its distance from the centre against the half width.
struct VocalSeatTolerances {
    double vocal_to_bed_target_lu = 2.0;  // genre default, operator range +1..+4
    double vocal_to_bed_tol_lu = 1.0;
    double level_iqr_max_lu = 3.0;
    double masking_loss_max_db = 4.0;
    double tonal_rms_max_db = 2.0;
    double sibilance_max_db = 6.0;
    double crest_min_db = 8.0, crest_max_db = 14.0;
    double dr_min_db = 8.0, dr_max_db = 16.0;
    double rt60_max_s = 1.2;
    double ducking_max_db = 2.0;
};

namespace seat_detail {

struct Field {
    const char* name;
    SeatValue VocalSeatFeatures::*member;
};

inline const std::vector<Field>& fields() {
    static const std::vector<Field> f = {
        {"vocal_to_bed_lu", &VocalSeatFeatures::vocal_to_bed_lu},
        {"level_iqr_lu", &VocalSeatFeatures::level_iqr_lu},
        {"masking_loss_db", &VocalSeatFeatures::masking_loss_db},
        {"tonal_rms_db", &VocalSeatFeatures::tonal_rms_db},
        {"sibilance_db", &VocalSeatFeatures::sibilance_db},
        {"crest_db", &VocalSeatFeatures::crest_db},
        {"direct_to_reverb_db", &VocalSeatFeatures::direct_to_reverb_db},
        {"reverb_rt60_s", &VocalSeatFeatures::reverb_rt60_s},
        {"ducking_db", &VocalSeatFeatures::ducking_db},
    };
    return f;
}

// Ceiling rows use the ceiling itself as the tolerance: the distance is the
// value (floored at 0), so green <= ceiling, amber <= 2x ceiling.
inline FeatureResidual ceiling(const char* name, double v, double max) {
    FeatureResidual r{"seat", name, std::fmax(v, 0.0), max, Verdict::Green, ""};
    r.verdict = verdict_for(r.distance, r.tolerance);
    return r;
}

inline FeatureResidual band(const char* name, double v, double lo, double hi) {
    const double half = 0.5 * (hi - lo);
    FeatureResidual r{"seat", name, std::fabs(v - 0.5 * (lo + hi)), half, Verdict::Green, ""};
    r.verdict = verdict_for(r.distance, r.tolerance);
    return r;
}

}  // namespace seat_detail

inline bool seat_tolerances_valid(const VocalSeatTolerances& t, std::string& error) {
    const double all[] = {t.vocal_to_bed_target_lu, t.vocal_to_bed_tol_lu, t.level_iqr_max_lu,
                          t.masking_loss_max_db,    t.tonal_rms_max_db,    t.sibilance_max_db,
                          t.crest_min_db,           t.crest_max_db,        t.dr_min_db,
                          t.dr_max_db,              t.rt60_max_s,          t.ducking_max_db};
    for (double d : all)
        if (!std::isfinite(d)) {
            error = "seat tolerances: non-finite figure";
            return false;
        }
    if (!(t.vocal_to_bed_tol_lu > 0.0) || !(t.level_iqr_max_lu > 0.0) || !(t.masking_loss_max_db > 0.0) ||
        !(t.tonal_rms_max_db > 0.0) || !(t.sibilance_max_db > 0.0) || !(t.rt60_max_s > 0.0) ||
        !(t.ducking_max_db > 0.0) || !(t.crest_max_db > t.crest_min_db) || !(t.dr_max_db > t.dr_min_db)) {
        error = "seat tolerances: a tolerance is not positive or a range is empty";
        return false;
    }
    return true;
}

// One residual per valid field, in the field order above.
inline std::vector<FeatureResidual> seat_residuals(const VocalSeatFeatures& f, const VocalSeatTolerances& t) {
    using namespace seat_detail;
    std::vector<FeatureResidual> out;
    if (f.vocal_to_bed_lu.valid) {
        FeatureResidual r{"seat", "vocal_to_bed_lu", std::fabs(f.vocal_to_bed_lu.value - t.vocal_to_bed_target_lu),
                          t.vocal_to_bed_tol_lu, Verdict::Green, ""};
        r.verdict = verdict_for(r.distance, r.tolerance);
        out.push_back(r);
    }
    if (f.level_iqr_lu.valid) out.push_back(ceiling("level_iqr_lu", f.level_iqr_lu.value, t.level_iqr_max_lu));
    if (f.masking_loss_db.valid)
        out.push_back(ceiling("masking_loss_db", f.masking_loss_db.value, t.masking_loss_max_db));
    if (f.tonal_rms_db.valid) out.push_back(ceiling("tonal_rms_db", f.tonal_rms_db.value, t.tonal_rms_max_db));
    if (f.sibilance_db.valid) out.push_back(ceiling("sibilance_db", f.sibilance_db.value, t.sibilance_max_db));
    if (f.crest_db.valid) out.push_back(band("crest_db", f.crest_db.value, t.crest_min_db, t.crest_max_db));
    if (f.direct_to_reverb_db.valid)
        out.push_back(band("direct_to_reverb_db", f.direct_to_reverb_db.value, t.dr_min_db, t.dr_max_db));
    if (f.reverb_rt60_s.valid) out.push_back(ceiling("reverb_rt60_s", f.reverb_rt60_s.value, t.rt60_max_s));
    if (f.ducking_db.valid) out.push_back(ceiling("ducking_db", f.ducking_db.value, t.ducking_max_db));
    return out;
}

// ---- JSON: {"schema":1, "<field>": {"value": x, "valid": b}, ...} --------

inline json::Value seat_features_json(const VocalSeatFeatures& f) {
    using json::Value;
    Value root = Value::object();
    root.set("schema", Value::integer(kVocalSeatFeaturesSchema));
    for (const auto& fd : seat_detail::fields()) {
        const SeatValue& v = f.*fd.member;
        Value o = Value::object();
        o.set("value", tonematch_json::num(v.valid ? v.value : 0.0));
        o.set("valid", Value::boolean(v.valid));
        root.set(fd.name, std::move(o));
    }
    return root;
}

// Strict: schema exact, every field present, no unknown key, finite values.
inline bool parse_seat_features(const json::Value& root, VocalSeatFeatures& out, std::string& error) {
    namespace tj = tonematch_json;
    const char* doc = "seat features";
    static const auto keys = {"schema",       "vocal_to_bed_lu", "level_iqr_lu",        "masking_loss_db",
                              "tonal_rms_db", "sibilance_db",    "crest_db",            "direct_to_reverb_db",
                              "reverb_rt60_s", "ducking_db"};
    std::int64_t schema = 0;
    if (!tj::keys_ok(root, keys, keys, doc, error) || !tj::read_int(root, "schema", schema, doc, error)) return false;
    if (schema != kVocalSeatFeaturesSchema) {
        error = "seat features: schema " + std::to_string(schema) + " is not supported";
        return false;
    }
    VocalSeatFeatures f;
    for (const auto& fd : seat_detail::fields()) {
        const json::Value& o = *root.find(fd.name);
        SeatValue& v = f.*fd.member;
        if (!tj::keys_ok(o, {"value", "valid"}, {"value", "valid"}, doc, error) ||
            !tj::read_double(o, "value", v.value, doc, error) || !tj::read_bool(o, "valid", v.valid, doc, error))
            return false;
    }
    out = f;
    return true;
}

}  // namespace sonora::analyze
