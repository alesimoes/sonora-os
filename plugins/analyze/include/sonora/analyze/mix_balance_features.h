// SPDX-License-Identifier: GPL-3.0-or-later
//
// What Mix Balance measures (ADR-0315 §2): the mix bus's long-term spectrum
// and band dynamics in eight fixed bands, its crest, each track's own bands,
// and pairwise masking in ERB bands (Glasberg & Moore 1990 ERB-number scale;
// the pairwise, symmetric reading after Ronan et al., arXiv 1803.09960).
// All measured after the bus is normalised to -23 LUFS, so the numbers are
// shape, not level. A value that cannot be measured is invalid, never 0.
// Offline only; allocates.
#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "sonora/analyze/tonematch_json.h"

namespace sonora::analyze {

constexpr int kMixFeaturesSchema = 1;
constexpr std::size_t kMixBands = 8;
// Band b spans [edge[b], edge[b+1]) Hz: sub, low, low-mid, mid, upper-mid,
// presence, brilliance, air. Fixed by ADR-0315; a change is a schema bump.
constexpr double kMixBandEdgesHz[kMixBands + 1] = {20, 60, 150, 400, 1000, 2500, 6000, 12000, 20000};

// Masking band b spans ERB-number [b+1, b+2): about 25 Hz to 20.5 kHz.
constexpr int kMaskingBands = 41;
// A maskee within this many dB below its masker, both active, is contested.
constexpr double kMaskingWindowDb = 6.0;

// Glasberg & Moore (1990): ERB-number E -> frequency.
inline double erb_number_to_hz(double e) { return (std::pow(10.0, e / 21.4) - 1.0) / 0.00437; }
inline double masking_band_low_hz(int b) { return erb_number_to_hz(double(b + 1)); }
inline double masking_band_high_hz(int b) { return erb_number_to_hz(double(b + 2)); }

using MixBandArray = std::array<double, kMixBands>;

// Spectrum: band level in dB relative to the broadband level (tilt is kept;
// the distance removes it). Dynamics: P95 - P10 of the 400 ms short-term
// band level, dB. Crest: peak over RMS per band, dB.
struct MixBandSet {
    bool valid = false;
    MixBandArray db{};
};

// One contested (masker, maskee, band) cell; cells below the window are not
// listed, so the matrix stays sparse. `contested_db` is how far inside the
// 6 dB window the maskee sits on average over its contested frames (0 = at
// the edge, 6 = level with the masker); the "improves >= 3 dB" tolerance is
// read on it.
struct MaskingCell {
    std::string masker;
    std::string maskee;
    int band = 0;
    double contested_fraction = 0.0;  // of the frames where both are active
    double contested_db = 0.0;
};

struct TrackFeatures {
    std::string track_id;
    MixBandSet spectrum;
    MixBandSet dynamics;
};

struct MixFeatures {
    MixBandSet bus_spectrum;
    MixBandSet bus_dynamics;
    MixBandSet bus_band_crest;
    bool crest_valid = false;
    double crest_db = 0.0;          // broadband peak over RMS
    double integrated_lufs = 0.0;   // before normalisation; ADR-0315 §5 holds it +-0.5 LU
    std::vector<TrackFeatures> tracks;
    std::vector<MaskingCell> masking;

    const TrackFeatures* find_track(const std::string& id) const {
        for (const auto& t : tracks)
            if (t.track_id == id) return &t;
        return nullptr;
    }
};

// The worst contested cell where `maskee` yields; nullptr when none.
inline const MaskingCell* worst_masking(const MixFeatures& f, const std::string& maskee) {
    const MaskingCell* worst = nullptr;
    for (const auto& c : f.masking)
        if (c.maskee == maskee && (!worst || c.contested_db > worst->contested_db)) worst = &c;
    return worst;
}

// Band names, the ids residuals and the diff lines use.
inline const char* mix_band_name(std::size_t b) noexcept {
    static const char* const kNames[kMixBands] = {"sub", "low", "low_mid", "mid",
                                                  "upper_mid", "presence", "brilliance", "air"};
    return b < kMixBands ? kNames[b] : "";
}

// ---- JSON --------------------------------------------------------------

namespace mix_features_detail {

constexpr const char* kDoc = "mix features";

inline json::Value band_set_json(const MixBandSet& s) {
    json::Value db = json::Value::array();
    for (double v : s.db) db.push(tonematch_json::num(v));
    json::Value o = json::Value::object();
    o.set("valid", json::Value::boolean(s.valid));
    o.set("db", std::move(db));
    return o;
}

inline bool read_band_set(const json::Value& parent, const char* key, MixBandSet& s, std::string& error) {
    namespace tj = tonematch_json;
    const json::Value* o = parent.find(key);
    if (!o || !tj::keys_ok(*o, {"valid", "db"}, {"valid", "db"}, kDoc, error) ||
        !tj::read_bool(*o, "valid", s.valid, kDoc, error))
        return false;
    const json::Value* db = o->find("db");
    if (!db->is_array() || db->items().size() != kMixBands) {
        error = std::string("mix features: '") + key + ".db' must hold 8 numbers";
        return false;
    }
    for (std::size_t i = 0; i < kMixBands; ++i) {
        const json::Value& v = db->items()[i];
        if (!v.is_number() || !v.to_double(s.db[i]) || !std::isfinite(s.db[i])) {
            error = std::string("mix features: '") + key + ".db' holds a non-finite value";
            return false;
        }
    }
    return true;
}

inline bool read_cell(const json::Value& o, MaskingCell& c, std::string& error) {
    namespace tj = tonematch_json;
    std::int64_t band = 0;
    if (!tj::keys_ok(o, {"masker", "maskee", "band", "contested_fraction", "contested_db"},
                     {"masker", "maskee", "band", "contested_fraction", "contested_db"}, kDoc, error) ||
        !tj::read_string(o, "masker", c.masker, kDoc, error) || !tj::read_string(o, "maskee", c.maskee, kDoc, error) ||
        !tj::read_int(o, "band", band, kDoc, error) ||
        !tj::read_double(o, "contested_fraction", c.contested_fraction, kDoc, error) ||
        !tj::read_double(o, "contested_db", c.contested_db, kDoc, error))
        return false;
    if (band < 0 || band >= kMaskingBands || c.masker.empty() || c.masker == c.maskee ||
        c.contested_fraction < 0.0 || c.contested_fraction > 1.0 || c.contested_db < 0.0 ||
        c.contested_db > kMaskingWindowDb) {
        error = "mix features: masking cell out of range";
        return false;
    }
    c.band = static_cast<int>(band);
    return true;
}

}  // namespace mix_features_detail

inline json::Value mix_features_json(const MixFeatures& f) {
    using json::Value;
    using mix_features_detail::band_set_json;
    using tonematch_json::num;
    Value tracks = Value::array();
    for (const auto& t : f.tracks) {
        Value o = Value::object();
        o.set("track_id", Value::string(t.track_id));
        o.set("spectrum", band_set_json(t.spectrum));
        o.set("dynamics", band_set_json(t.dynamics));
        tracks.push(std::move(o));
    }
    Value masking = Value::array();
    for (const auto& c : f.masking) {
        Value o = Value::object();
        o.set("masker", Value::string(c.masker));
        o.set("maskee", Value::string(c.maskee));
        o.set("band", Value::integer(c.band));
        o.set("contested_fraction", num(c.contested_fraction));
        o.set("contested_db", num(c.contested_db));
        masking.push(std::move(o));
    }
    Value root = Value::object();
    root.set("schema", Value::integer(kMixFeaturesSchema));
    root.set("bus_spectrum", band_set_json(f.bus_spectrum));
    root.set("bus_dynamics", band_set_json(f.bus_dynamics));
    root.set("bus_band_crest", band_set_json(f.bus_band_crest));
    root.set("crest_valid", Value::boolean(f.crest_valid));
    root.set("crest_db", num(f.crest_db));
    root.set("integrated_lufs", num(f.integrated_lufs));
    root.set("tracks", std::move(tracks));
    root.set("masking", std::move(masking));
    return root;
}

// Strict: unknown or missing keys, a band array not of 8, a non-finite
// number, a duplicate track id, or a cell naming a track not listed is refused.
inline bool parse_mix_features(const json::Value& root, MixFeatures& out, std::string& error) {
    namespace tj = tonematch_json;
    using namespace mix_features_detail;
    std::int64_t schema = 0;
    if (!tj::keys_ok(root,
                     {"schema", "bus_spectrum", "bus_dynamics", "bus_band_crest", "crest_valid", "crest_db",
                      "integrated_lufs", "tracks", "masking"},
                     {"schema", "bus_spectrum", "bus_dynamics", "bus_band_crest", "crest_valid", "crest_db",
                      "integrated_lufs", "tracks", "masking"},
                     kDoc, error) ||
        !tj::read_int(root, "schema", schema, kDoc, error))
        return false;
    if (schema != kMixFeaturesSchema) {
        error = "mix features: schema " + std::to_string(schema) + " is not supported";
        return false;
    }
    MixFeatures f;
    if (!read_band_set(root, "bus_spectrum", f.bus_spectrum, error) ||
        !read_band_set(root, "bus_dynamics", f.bus_dynamics, error) ||
        !read_band_set(root, "bus_band_crest", f.bus_band_crest, error) ||
        !tj::read_bool(root, "crest_valid", f.crest_valid, kDoc, error) ||
        !tj::read_double(root, "crest_db", f.crest_db, kDoc, error) ||
        !tj::read_double(root, "integrated_lufs", f.integrated_lufs, kDoc, error))
        return false;
    const json::Value* tracks = root.find("tracks");
    const json::Value* masking = root.find("masking");
    if (!tracks->is_array() || !masking->is_array()) {
        error = "mix features: 'tracks' and 'masking' must be arrays";
        return false;
    }
    for (const auto& o : tracks->items()) {
        TrackFeatures t;
        if (!tj::keys_ok(o, {"track_id", "spectrum", "dynamics"}, {"track_id", "spectrum", "dynamics"}, kDoc, error) ||
            !tj::read_string(o, "track_id", t.track_id, kDoc, error) ||
            !read_band_set(o, "spectrum", t.spectrum, error) || !read_band_set(o, "dynamics", t.dynamics, error))
            return false;
        if (t.track_id.empty() || f.find_track(t.track_id)) {
            error = "mix features: empty or duplicate track id '" + t.track_id + "'";
            return false;
        }
        f.tracks.push_back(std::move(t));
    }
    for (const auto& o : masking->items()) {
        MaskingCell c;
        if (!read_cell(o, c, error)) return false;
        if (!f.find_track(c.masker) || !f.find_track(c.maskee)) {
            error = "mix features: masking cell names a track not listed";
            return false;
        }
        f.masking.push_back(std::move(c));
    }
    out = std::move(f);
    return true;
}

}  // namespace sonora::analyze
