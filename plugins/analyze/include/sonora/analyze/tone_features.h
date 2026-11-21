// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tone features (ADR-0309): what a sound's tone is measured as, for the
// tonematch pass and every pass that reuses its core (drums ADR-0311, Vocal
// Glue's seat, mix balance, master). The wire shape is generic on purpose:
// a FeatureSet is a list of named *families*, each a list of named values
// of fixed length with a validity flag, checked against a registry. A new
// instrument class adds families to the registry (and its tolerances to
// its profile); it never forks the struct, the parser or the metric.
//
// Measures are taken on a loudness-normalised 48 kHz mono sum of the region
// (ADR-0309 §2); the extractors live in src/ (PR-B), not here.
//
// Offline only (sonora-analyze, ADR-0011 §3.4): allocates, never reachable
// from a `process`.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "sonora/analyze/tonematch_json.h"

namespace sonora::analyze {

constexpr int kFeatureSetSchema = 1;

// The fine spectrum: 1/12-octave bands from 80 Hz, 80 bands (to ~8.06 kHz).
// Band k spans 80 * 2^(k/12) .. 80 * 2^((k+1)/12) Hz.
constexpr int kFineBands = 80;
constexpr double kFineLowHz = 80.0;
// MFCC 1-13: mean then standard deviation, one value of 26.
constexpr int kMfccCoeffs = 13;
// Harmonics H2..H7 relative to H1.
constexpr int kHarmonicCount = 6;

// One named value of a family. `values.size()` is fixed by the registry;
// when `valid` is false the numbers mean nothing (written as 0) and every
// tolerance on it is skipped, so a missing measure (no sustained note
// found, a region too short) is visible and never a silent zero.
struct FeatureValue {
    std::string id;
    std::vector<double> values;
    bool valid = false;
};

struct FeatureFamilyResult {
    std::string family;
    std::vector<FeatureValue> values;
};

// A measured tone. Families in registry order, values in spec order: the
// writer emits what it holds, so a producer builds them in that order.
struct FeatureSet {
    std::vector<FeatureFamilyResult> families;

    const FeatureValue* find(std::string_view family, std::string_view value) const {
        for (const auto& f : families)
            if (f.family == family)
                for (const auto& v : f.values)
                    if (v.id == value) return &v;
        return nullptr;
    }
};

// ---- registry ----------------------------------------------------------

struct FeatureValueSpec {
    const char* id;
    int length;
};

struct FeatureFamilySpec {
    const char* family;
    std::vector<FeatureValueSpec> values;
};

// The drum hit spectrum (ADR-0325 §1): 1/12-octave bands from 30 Hz, 104
// bands (to ~12.2 kHz), because a kick's body and sub sit below the guitar
// grid's 80 Hz floor.
constexpr int kHitBands = 104;
constexpr double kHitLowHz = 30.0;

// Every family the pass knows. Guitar families are ADR-0309's; the drum
// families (measured on the average of the clean hits, hit_features.h) are
// ADR-0325's; later classes append rows here, nothing else changes.
inline const std::vector<FeatureFamilySpec>& feature_registry() {
    static const std::vector<FeatureFamilySpec> kRegistry = {
        {"spectrum", {{"fine_db", kFineBands}}},
        {"timbre", {{"mfcc", 2 * kMfccCoeffs}}},
        {"harmonics", {{"levels_db", kHarmonicCount}, {"odd_even_db", 1}, {"slope_db_per_10db", 1}}},
        {"dynamics", {{"crest_db", 1}, {"onset_sustain_db", 1}, {"decay_ms", 1}}},
        {"fizz", {{"flatness", 1}, {"level_db", 1}}},
        // Drums: 10-90 % rise; peak over the 50 ms RMS.
        {"attack", {{"rise_ms", 1}, {"prominence_db", 1}}},
        // The body mode (kick 40-120 Hz, snare 150-300 Hz) and its level.
        {"body", {{"f0_hz", 1}, {"level_db", 1}}},
        {"sub", {{"level_db", 1}}},  // 30-60 Hz, kick only
        // Kick 2-6 kHz click; snare 2-10 kHz wires (level and flatness).
        {"click_wires", {{"level_db", 1}, {"flatness", 1}}},
        {"ring", {{"level_db", 1}}},  // snare: 200 Hz-1 kHz peaks lasting > 80 ms
        {"decay", {{"t20_ms", 1}}},
        {"hit_spectrum", {{"fine_db", kHitBands}}},
        // Crest of the hit; H2 and H3 of the body mode relative to H1.
        {"saturation", {{"crest_db", 1}, {"h2_h3_db", 2}}},
    };
    return kRegistry;
}

inline const FeatureFamilySpec* find_family_spec(std::string_view family) {
    for (const auto& f : feature_registry())
        if (family == f.family) return &f;
    return nullptr;
}

// An empty set holding every value of `families`, all invalid and zero:
// what an extractor fills in.
inline FeatureSet make_feature_set(const std::vector<std::string>& families) {
    FeatureSet s;
    for (const auto& name : families) {
        const FeatureFamilySpec* spec = find_family_spec(name);
        if (!spec) continue;
        FeatureFamilyResult r;
        r.family = spec->family;
        for (const auto& v : spec->values) r.values.push_back({v.id, std::vector<double>(v.length, 0.0), false});
        s.families.push_back(std::move(r));
    }
    return s;
}

// ---- tolerances and the metric (ADR-0309 §2) ---------------------------

enum class FeatureMetric {
    RmsMeanRemoved,  // spectrum: RMS of the difference after removing each side's mean, dB
    Euclidean,       // vector distance (MFCC)
    MaxAbs,          // largest element-wise |difference| (harmonic levels)
    Abs,             // |difference| of a scalar
    Relative,        // |difference| / |reference| of a scalar (decay time)
};

struct FeatureTolerance {
    std::string family;
    std::string value;
    FeatureMetric metric = FeatureMetric::Abs;
    double tolerance = 1.0;  // > 0; the green bound of the distance
};

using ToneTolerances = std::vector<FeatureTolerance>;

// The guitar table of ADR-0309 §2 (starting values, tuned from the owner's
// ABX). onset_sustain_db has no row in the plan's table; 1.5 dB like crest.
inline ToneTolerances guitar_tolerances() {
    using M = FeatureMetric;
    return {
        {"spectrum", "fine_db", M::RmsMeanRemoved, 1.5},
        {"timbre", "mfcc", M::Euclidean, 2.0},
        {"harmonics", "levels_db", M::MaxAbs, 3.0},
        {"harmonics", "odd_even_db", M::Abs, 2.0},
        {"harmonics", "slope_db_per_10db", M::Abs, 2.0},
        {"dynamics", "crest_db", M::Abs, 1.5},
        {"dynamics", "onset_sustain_db", M::Abs, 1.5},
        {"dynamics", "decay_ms", M::Relative, 0.2},
        {"fizz", "flatness", M::Abs, 0.05},
        {"fizz", "level_db", M::Abs, 2.0},
    };
}

// Distance between two same-length vectors under `m`. NaN when the lengths
// differ or are zero (a caller bug, never a measured result).
inline double feature_distance(FeatureMetric m, const std::vector<double>& ref, const std::vector<double>& ours) {
    const std::size_t n = ref.size();
    if (n == 0 || ours.size() != n) return std::nan("");
    double acc = 0.0;
    switch (m) {
    case FeatureMetric::RmsMeanRemoved: {
        double mr = 0.0, mo = 0.0;
        for (std::size_t i = 0; i < n; ++i) mr += ref[i], mo += ours[i];
        mr /= double(n), mo /= double(n);
        for (std::size_t i = 0; i < n; ++i) acc += std::pow((ours[i] - mo) - (ref[i] - mr), 2.0);
        return std::sqrt(acc / double(n));
    }
    case FeatureMetric::Euclidean:
        for (std::size_t i = 0; i < n; ++i) acc += (ours[i] - ref[i]) * (ours[i] - ref[i]);
        return std::sqrt(acc);
    case FeatureMetric::MaxAbs:
        for (std::size_t i = 0; i < n; ++i) acc = std::max(acc, std::fabs(ours[i] - ref[i]));
        return acc;
    case FeatureMetric::Abs:
        return std::fabs(ours[0] - ref[0]);
    case FeatureMetric::Relative:
        // A reference of 0 has no relative scale; any difference is total.
        return ref[0] == 0.0 ? (ours[0] == 0.0 ? 0.0 : 1e9) : std::fabs(ours[0] - ref[0]) / std::fabs(ref[0]);
    }
    return std::nan("");
}

// ---- JSON --------------------------------------------------------------

// {"schema":1,"families":[{"family":"spectrum","values":[{"id":"fine_db",
// "valid":true,"values":[...]}]}]}. Figures go through a float, as every
// sonora-analyze report's do.
inline json::Value feature_set_json(const FeatureSet& s) {
    using json::Value;
    Value fams = Value::array();
    for (const auto& f : s.families) {
        Value vals = Value::array();
        for (const auto& v : f.values) {
            Value o = Value::object();
            o.set("id", Value::string(v.id));
            o.set("valid", Value::boolean(v.valid));
            Value a = Value::array();
            for (double x : v.values) a.push(tonematch_json::num(v.valid ? x : 0.0));
            o.set("values", std::move(a));
            vals.push(std::move(o));
        }
        Value fo = Value::object();
        fo.set("family", Value::string(f.family));
        fo.set("values", std::move(vals));
        fams.push(std::move(fo));
    }
    Value root = Value::object();
    root.set("schema", Value::integer(kFeatureSetSchema));
    root.set("families", std::move(fams));
    return root;
}

namespace feature_detail {

inline bool read_value(const json::Value& o, const FeatureFamilySpec& spec, FeatureValue& out, std::string& error) {
    namespace tj = tonematch_json;
    const char* doc = "feature set";
    if (!tj::keys_ok(o, {"id", "valid", "values"}, {"id", "valid", "values"}, doc, error) ||
        !tj::read_string(o, "id", out.id, doc, error) || !tj::read_bool(o, "valid", out.valid, doc, error))
        return false;
    const FeatureValueSpec* vs = nullptr;
    for (const auto& v : spec.values)
        if (out.id == v.id) vs = &v;
    if (!vs) {
        error = "feature set: family '" + std::string(spec.family) + "' has no value '" + out.id + "'";
        return false;
    }
    const json::Value* a = o.find("values");
    if (!a->is_array() || a->items().size() != static_cast<std::size_t>(vs->length)) {
        error = "feature set: '" + out.id + "' must hold " + std::to_string(vs->length) + " numbers";
        return false;
    }
    out.values.clear();
    for (const auto& x : a->items()) {
        double d = 0.0;
        if (!x.is_number() || !x.to_double(d) || !std::isfinite(d)) {
            error = "feature set: '" + out.id + "' holds a value that is not a finite number";
            return false;
        }
        out.values.push_back(d);
    }
    return true;
}

inline bool read_family(const json::Value& o, FeatureFamilyResult& out, std::string& error) {
    namespace tj = tonematch_json;
    if (!tj::keys_ok(o, {"family", "values"}, {"family", "values"}, "feature set", error) ||
        !tj::read_string(o, "family", out.family, "feature set", error))
        return false;
    const FeatureFamilySpec* spec = find_family_spec(out.family);
    if (!spec) {
        error = "feature set: unknown family '" + out.family + "'";
        return false;
    }
    const json::Value* vals = o.find("values");
    if (!vals->is_array()) {
        error = "feature set: '" + out.family + "' values is not an array";
        return false;
    }
    for (const auto& v : vals->items()) {
        FeatureValue fv;
        if (!read_value(v, *spec, fv, error)) return false;
        for (const auto& seen : out.values)
            if (seen.id == fv.id) {
                error = "feature set: value '" + fv.id + "' repeated";
                return false;
            }
        out.values.push_back(std::move(fv));
    }
    return true;
}

}  // namespace feature_detail

// Strict: schema exactly kFeatureSetSchema, known families and values,
// exact lengths, finite numbers, no repeats, no unknown key.
inline bool parse_feature_set(const json::Value& root, FeatureSet& out, std::string& error) {
    namespace tj = tonematch_json;
    std::int64_t schema = 0;
    if (!tj::keys_ok(root, {"schema", "families"}, {"schema", "families"}, "feature set", error) ||
        !tj::read_int(root, "schema", schema, "feature set", error))
        return false;
    if (schema != kFeatureSetSchema) {
        error = "feature set: schema " + std::to_string(schema) + " is not supported";
        return false;
    }
    const json::Value* fams = root.find("families");
    if (!fams->is_array()) {
        error = "feature set: 'families' is not an array";
        return false;
    }
    FeatureSet s;
    for (const auto& f : fams->items()) {
        FeatureFamilyResult r;
        if (!feature_detail::read_family(f, r, error)) return false;
        for (const auto& seen : s.families)
            if (seen.family == r.family) {
                error = "feature set: family '" + r.family + "' repeated";
                return false;
            }
        s.families.push_back(std::move(r));
    }
    out = std::move(s);
    return true;
}

inline bool parse_feature_set(std::string_view text, FeatureSet& out, std::string& error) {
    json::Value root;
    return tonematch_json::parse_root(text, root, "feature set", error) && parse_feature_set(root, out, error);
}

}  // namespace sonora::analyze
