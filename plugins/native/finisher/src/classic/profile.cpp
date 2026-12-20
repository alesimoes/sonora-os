// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/finisher/profile.h"

#include <cmath>

#include "sonora/finisher/json_reader.h"
#include "sonora/tonaltrim/bands.h"

namespace sonora::finisher {

bool curve_from_points(const std::vector<double>& hz, const std::vector<double>& db, BandArray& out,
                       std::string& error) {
    if (hz.size() != db.size() || hz.size() < 2 || hz.size() > kMaxCurvePoints) {
        error = "a curve needs 2 to 64 points, as many hz as db";
        return false;
    }
    for (std::size_t i = 0; i < hz.size(); ++i) {
        if (!(hz[i] > 0.0) || !std::isfinite(hz[i]) || !std::isfinite(db[i]) || (i > 0 && hz[i] <= hz[i - 1])) {
            error = "curve points must be finite, with hz > 0 and ascending";
            return false;
        }
    }
    const BandArray centres = tonaltrim::band_centres();
    for (std::uint32_t b = 0; b < kBands; ++b) {
        const double f = centres[b];
        if (f <= hz.front()) {
            out[b] = db.front();
            continue;
        }
        if (f >= hz.back()) {
            out[b] = db.back();
            continue;
        }
        std::size_t i = 1;
        while (hz[i] < f) ++i;
        const double t = std::log(f / hz[i - 1]) / std::log(hz[i] / hz[i - 1]);
        out[b] = db[i - 1] + t * (db[i] - db[i - 1]);
    }
    return true;
}

namespace {

using detail::Reader;
using json::Value;

bool read_curve(Reader& r, const Value& parent, const char* key, BandArray& out) {
    const Value* c = r.object(parent, key);
    if (c == nullptr || !r.only(*c, {"hz", "db"}, key)) return false;
    std::vector<double> hz, db;
    if (!r.numbers(*c, "hz", hz) || !r.numbers(*c, "db", db)) return false;
    std::string why;
    if (!curve_from_points(hz, db, out, why)) return r.fail(std::string("\"") + key + "\": " + why);
    return true;
}

bool read_dynamics(Reader& r, const Value& parent, DynamicsSpec& d) {
    const Value* o = r.object(parent, "dynamics");
    if (o == nullptr) return false;
    return r.only(*o, {"threshold_db", "ratio", "attack_ms", "release_ms", "max_gr_db"}, "dynamics") &&
           r.number(*o, "threshold_db", d.threshold_db) && r.number(*o, "ratio", d.ratio) &&
           r.number(*o, "attack_ms", d.attack_ms) && r.number(*o, "release_ms", d.release_ms) &&
           r.number(*o, "max_gr_db", d.max_gr_db);
}

bool read_profile(Reader& r, const Value& v, Variant scope, Profile& p) {
    if (!v.is_object()) return r.fail("a profile is not an object");
    if (!r.only(v, {"id", "name", "source", "spectrum", "side", "band_hz", "tonal", "air_max_db", "dynamics"},
                "profile"))
        return false;
    p.scope = scope;
    if (!r.text(v, "id", p.id) || p.id.empty()) return r.fail("a profile has no id");
    if (!r.text(v, "source", p.source) || p.source.empty()) return r.fail("profile \"" + p.id + "\" names no source");
    const Value* name = r.object(v, "name");
    if (name == nullptr || !r.only(*name, {"en", "pt"}, "name") || !r.text(*name, "en", p.name_en) ||
        !r.text(*name, "pt", p.name_pt))
        return false;
    std::vector<double> band;
    if (!read_curve(r, v, "spectrum", p.rt.target_db) || !r.numbers(v, "band_hz", band)) return false;
    // A track profile has one curve for both channels, so `side` was dead
    // there (ADR-0356): old files may carry it and it is ignored. The master's
    // width stage steers to it, so it stays required there.
    if (scope == Variant::Master && !read_curve(r, v, "side", p.rt.side_db)) return false;
    if (band.size() != 2 || !(band[0] > 0.0) || !(band[1] > band[0]))
        return r.fail("\"band_hz\" is [low, high] with 0 < low < high");
    p.rt.low_hz = band[0];
    p.rt.high_hz = band[1];
    if (!r.number(v, "tonal", p.rt.tonal_weight) || !r.number(v, "air_max_db", p.rt.air_max_db) ||
        !read_dynamics(r, v, p.rt.dynamics))
        return false;
    // The same clamps the audio thread applies, so what a test or an editor
    // reads here is what will run.
    Params probe;
    probe.profile = p.rt;
    p.rt = sanitize(probe).profile;
    return true;
}

std::vector<Profile> parse_embedded(Variant scope) {
    std::vector<Profile> set;
    std::string error;
    if (!parse_profiles(embedded_profiles_json(scope), set, error)) set.clear();
    return set;
}

}  // namespace

bool parse_profiles(std::string_view text, std::vector<Profile>& out, std::string& error) {
    Reader r("finisher profiles");
    Value root;
    if (!r.parse(text, root) || !r.only(root, {"schema", "scope", "profiles"}, "document")) {
        error = r.error;
        return false;
    }
    double schema = 0.0;
    std::string scope_text;
    const Value* list = nullptr;
    if (r.number(root, "schema", schema) && r.text(root, "scope", scope_text)) list = r.array(root, "profiles");
    if (list != nullptr && schema != kProfileSchema) r.fail("unsupported schema");
    if (list != nullptr && scope_text != "master" && scope_text != "track") r.fail("\"scope\" is master or track");
    if (list != nullptr && (list->items().empty() || list->items().size() > kMaxProfiles))
        r.fail("1 to 32 profiles");
    if (!r.error.empty()) {
        error = r.error;
        return false;
    }
    const Variant scope = scope_text == "track" ? Variant::Track : Variant::Master;
    std::vector<Profile> set;
    for (const Value& v : list->items()) {
        Profile p;
        if (!read_profile(r, v, scope, p)) break;
        if (find_profile(set, p.id) != nullptr) {
            r.fail("duplicate profile id \"" + p.id + "\"");
            break;
        }
        set.push_back(std::move(p));
    }
    if (!r.error.empty()) {
        error = r.error;
        return false;
    }
    out = std::move(set);
    return true;
}

const std::vector<Profile>& factory_profiles(Variant scope) {
    // Function-local statics: initialised once, thread-safe (C++11).
    static const std::vector<Profile> master = parse_embedded(Variant::Master);
    static const std::vector<Profile> track = parse_embedded(Variant::Track);
    return scope == Variant::Track ? track : master;
}

const Profile* find_profile(const std::vector<Profile>& set, std::string_view id) {
    for (const Profile& p : set)
        if (p.id == id) return &p;
    return nullptr;
}

const Profile* suggest_profile(const std::vector<Profile>& set, const BandArray& measured_db) {
    const BandArray centres = tonaltrim::band_centres();
    const Profile* best = nullptr;
    double best_rms = 0.0;
    for (const Profile& p : set) {
        double sm = 0.0, st = 0.0;
        int n = 0;
        for (std::uint32_t b = 0; b < kBands; ++b) {
            if (centres[b] < p.rt.low_hz || centres[b] > p.rt.high_hz || !std::isfinite(measured_db[b])) continue;
            sm += measured_db[b];
            st += p.rt.target_db[b];
            ++n;
        }
        if (n < 4) continue;
        double sum2 = 0.0;
        for (std::uint32_t b = 0; b < kBands; ++b) {
            if (centres[b] < p.rt.low_hz || centres[b] > p.rt.high_hz || !std::isfinite(measured_db[b])) continue;
            const double d = (measured_db[b] - sm / n) - (p.rt.target_db[b] - st / n);
            sum2 += d * d;
        }
        // Energy outside a profile's limits speaks against it: a bass
        // profile must not win on a full-range source just because the low
        // end agrees.
        double outside = 0.0;
        int n_out = 0;
        for (std::uint32_t b = 0; b < kBands; ++b) {
            if ((centres[b] >= p.rt.low_hz && centres[b] <= p.rt.high_hz) || !std::isfinite(measured_db[b])) continue;
            const double over = measured_db[b] - sm / n + 12.0;  // within 12 dB of the in-band mean
            if (over > 0.0) outside += over * over;
            ++n_out;
        }
        const double rms = std::sqrt((sum2 + outside) / (n + n_out));
        if (best == nullptr || rms < best_rms) {
            best = &p;
            best_rms = rms;
        }
    }
    return best;
}

}  // namespace sonora::finisher
