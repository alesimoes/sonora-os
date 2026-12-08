// SPDX-License-Identifier: GPL-3.0-or-later
//
// What Mix Balance aims at (ADR-0315 §3): a genre curve from our own table
// (`plugins/analyze/data/mix_targets.json`) or the operator's reference
// file, the tolerance table, and the hard do-no-harm limits the proposal
// never crosses (limits are validated, not weighed in a cost).
//
// The table carries its provenance: every source is our own recording or
// CC0 / CC-BY, and non-commercial data is refused at load (ADR-0011 §4.6,
// unclear means excluded). Until measured curves exist the table is the
// provisional Flat + pink-tilt family, labelled so. Offline only; allocates.
#pragma once

#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "sonora/analyze/mix_balance_features.h"

namespace sonora::analyze {

constexpr int kMixTargetsSchema = 1;

// Green tolerances of ADR-0315 §2. Amber is up to twice (verdict_for).
struct MixTolerances {
    double band_db = 2.0;              // each bus band, tilt removed
    double band_mean_abs_db = 1.0;     // mean |deviation| over the 8 bands
    double masking_improve_db = 3.0;   // worst contested cell drops by at least this
    double dynamics_db = 3.0;          // band P95-P10 range against the target's
    double crest_db = 2.0;             // broadband crest against the target's
    double crest_max_reduction_db = 4.0;
    double loudness_lu = 0.5;          // bus integrated loudness kept within this
};

// Hard limits (ADR-0315 §4): a proposal outside them is invalid.
struct MixLimits {
    double track_cut_db = 6.0;        // per-track eq: deepest cut at any band
    double track_boost_db = 3.0;      // per-track eq: highest boost
    double bus_eq_db = 3.0;           // bus eq: |gain| of any band
    int track_eq_bands = 3;           // gain bands in use (bells + shelves); a high-pass is extra
    int bus_eq_bands = 4;
    double multiband_ratio = 2.5;     // every band, bus and tracks
    double multiband_makeup_db = 4.0; // |make-up| per band
    double multiband_max_gr_db = 4.0; // gain reduction per band: the search's constraint
};

enum class MixGenre { Auto, Rock, Pop, Acoustic, Electronic, HipHop, Jazz, Speech, Flat };

inline const char* mix_genre_name(MixGenre g) noexcept {
    switch (g) {
    case MixGenre::Auto: return "auto";
    case MixGenre::Rock: return "rock";
    case MixGenre::Pop: return "pop";
    case MixGenre::Acoustic: return "acoustic";
    case MixGenre::Electronic: return "electronic";
    case MixGenre::HipHop: return "hip-hop";
    case MixGenre::Jazz: return "jazz";
    case MixGenre::Speech: return "speech";
    case MixGenre::Flat: return "flat";
    }
    return "auto";
}

inline bool parse_mix_genre(std::string_view s, MixGenre& out) noexcept {
    for (MixGenre g : {MixGenre::Auto, MixGenre::Rock, MixGenre::Pop, MixGenre::Acoustic, MixGenre::Electronic,
                       MixGenre::HipHop, MixGenre::Jazz, MixGenre::Speech, MixGenre::Flat})
        if (s == mix_genre_name(g)) {
            out = g;
            return true;
        }
    return false;
}

struct MixTargetCurve {
    MixGenre genre = MixGenre::Flat;  // never Auto in a table
    MixBandArray spectrum_db{};       // relative band levels
    MixBandArray dynamics_db{};       // P95-P10 range per band
    double crest_db = 0.0;
};

// Licences a curve's source may carry. Anything else, NC included, is refused.
inline bool mix_target_licence_ok(std::string_view l) noexcept {
    return l == "own" || l == "CC0-1.0" || l == "CC-BY-4.0" || l == "CC-BY-3.0";
}

struct MixTargetSource {
    std::string name;
    std::string licence;
};

struct MixTargetTable {
    bool provisional = true;
    std::vector<MixTargetSource> sources;  // may be empty only while provisional
    std::vector<MixTargetCurve> curves;

    const MixTargetCurve* find(MixGenre g) const {
        for (const auto& c : curves)
            if (c.genre == g) return &c;
        return nullptr;
    }
};

// Reference mode takes its curve from the operator's file (ADR-0072 loader).
struct MixTarget {
    bool reference = false;
    MixGenre genre = MixGenre::Auto;   // the asked genre; Auto resolves to `curve.genre`
    std::string reference_path;
    bool provisional = true;
    MixTargetCurve curve;
};

// Tilt-free distance (ADR-0315 §2): the mean of each array is removed, then
// the largest |difference| (the per-band tolerance reads this).
inline double band_max_deviation(const MixBandArray& a, const MixBandArray& b) {
    double ma = 0.0, mb = 0.0;
    for (std::size_t i = 0; i < kMixBands; ++i) {
        ma += a[i];
        mb += b[i];
    }
    ma /= double(kMixBands);
    mb /= double(kMixBands);
    double worst = 0.0;
    for (std::size_t i = 0; i < kMixBands; ++i) worst = std::fmax(worst, std::fabs((a[i] - ma) - (b[i] - mb)));
    return worst;
}

// "Auto": the curve nearest the mix's spectrum; ties keep the table's order.
// A mix of several instruments never gets the speech curve (ADR-0315,
// amendment 2026-12-08): a band whose spectrum happens to sit near a voice is
// still music, and the speech curve would thin it.
inline const MixTargetCurve* nearest_curve(const MixTargetTable& t, const MixBandArray& spectrum,
                                           bool multi_instrument = false) {
    const MixTargetCurve* best = nullptr;
    double best_d = std::numeric_limits<double>::infinity();
    for (const auto& c : t.curves) {
        if (multi_instrument && c.genre == MixGenre::Speech) continue;
        const double d = band_max_deviation(c.spectrum_db, spectrum);
        if (d < best_d) {
            best_d = d;
            best = &c;
        }
    }
    return best;
}

namespace mix_target_detail {

constexpr const char* kDoc = "mix targets";

inline bool read_array8(const json::Value& o, const char* key, MixBandArray& out, std::string& error) {
    const json::Value* a = o.find(key);
    if (!a || !a->is_array() || a->items().size() != kMixBands) {
        error = std::string("mix targets: '") + key + "' must hold 8 numbers";
        return false;
    }
    for (std::size_t i = 0; i < kMixBands; ++i)
        if (!a->items()[i].is_number() || !a->items()[i].to_double(out[i]) || !std::isfinite(out[i])) {
            error = std::string("mix targets: '") + key + "' holds a non-finite value";
            return false;
        }
    return true;
}

inline bool read_curve(const json::Value& o, MixTargetCurve& c, std::string& error) {
    namespace tj = tonematch_json;
    std::string genre;
    if (!tj::keys_ok(o, {"genre", "spectrum_db", "dynamics_db", "crest_db"},
                     {"genre", "spectrum_db", "dynamics_db", "crest_db"}, kDoc, error) ||
        !tj::read_string(o, "genre", genre, kDoc, error) || !read_array8(o, "spectrum_db", c.spectrum_db, error) ||
        !read_array8(o, "dynamics_db", c.dynamics_db, error) || !tj::read_double(o, "crest_db", c.crest_db, kDoc, error))
        return false;
    if (!parse_mix_genre(genre, c.genre) || c.genre == MixGenre::Auto) {
        error = "mix targets: unknown genre '" + genre + "'";
        return false;
    }
    for (double d : c.dynamics_db)
        if (d < 0.0) {
            error = "mix targets: a dynamics range is negative";
            return false;
        }
    return true;
}

}  // namespace mix_target_detail

// The table and its manifest check: a known genre at most once, Flat always
// present (the fallback), every source licence allowed, and sources listed
// unless the table says it is provisional.
inline bool parse_mix_targets(const json::Value& root, MixTargetTable& out, std::string& error) {
    namespace tj = tonematch_json;
    using namespace mix_target_detail;
    std::int64_t schema = 0;
    MixTargetTable t;
    if (!tj::keys_ok(root, {"schema", "provisional", "sources", "curves"},
                     {"schema", "provisional", "sources", "curves"}, kDoc, error) ||
        !tj::read_int(root, "schema", schema, kDoc, error) ||
        !tj::read_bool(root, "provisional", t.provisional, kDoc, error))
        return false;
    if (schema != kMixTargetsSchema) {
        error = "mix targets: schema " + std::to_string(schema) + " is not supported";
        return false;
    }
    const json::Value* sources = root.find("sources");
    const json::Value* curves = root.find("curves");
    if (!sources->is_array() || !curves->is_array()) {
        error = "mix targets: 'sources' and 'curves' must be arrays";
        return false;
    }
    for (const auto& o : sources->items()) {
        MixTargetSource s;
        if (!tj::keys_ok(o, {"name", "licence"}, {"name", "licence"}, kDoc, error) ||
            !tj::read_string(o, "name", s.name, kDoc, error) || !tj::read_string(o, "licence", s.licence, kDoc, error))
            return false;
        if (s.name.empty() || !mix_target_licence_ok(s.licence)) {
            error = "mix targets: source '" + s.name + "' has licence '" + s.licence + "', not allowed (ADR-0315 §3)";
            return false;
        }
        t.sources.push_back(std::move(s));
    }
    if (!t.provisional && t.sources.empty()) {
        error = "mix targets: measured curves must list their sources";
        return false;
    }
    for (const auto& o : curves->items()) {
        MixTargetCurve c;
        if (!read_curve(o, c, error)) return false;
        if (t.find(c.genre)) {
            error = std::string("mix targets: genre '") + mix_genre_name(c.genre) + "' twice";
            return false;
        }
        t.curves.push_back(c);
    }
    if (!t.find(MixGenre::Flat)) {
        error = "mix targets: the 'flat' curve is missing";
        return false;
    }
    out = std::move(t);
    return true;
}

// The asked genre, or the nearest curve for Auto (never speech for a
// multi-instrument mix). A genre the table lacks is refused, never replaced
// by another silently; speech asked by name is given.
inline bool resolve_mix_target(const MixTargetTable& t, MixGenre asked, const MixBandArray& mix_spectrum,
                               MixTarget& out, std::string& error, bool multi_instrument = false) {
    const MixTargetCurve* c =
        asked == MixGenre::Auto ? nearest_curve(t, mix_spectrum, multi_instrument) : t.find(asked);
    if (!c) {
        error = std::string("mix targets: no curve for '") + mix_genre_name(asked) + "'";
        return false;
    }
    out = MixTarget{};
    out.genre = asked;
    out.provisional = t.provisional;
    out.curve = *c;
    return true;
}

}  // namespace sonora::analyze
