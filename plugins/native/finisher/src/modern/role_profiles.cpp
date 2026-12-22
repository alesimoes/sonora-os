// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/finisher/modern/role_profiles.h"

#include <algorithm>

#include "sonora/finisher/classic/json_reader.h"
#include "sonora/finisher/modern/glue.h"

namespace sonora::finisher::modern {

namespace {

using detail::Reader;

constexpr const char* kExtraKeys[] = {"version", "modern", "paths", "cpu", "glue"};

bool parse_paths(Reader& r, const json::Value& v, std::vector<RolePath>& out) {
    if (!v.is_array()) return r.fail("\"paths\" is not an array");
    if (v.items().size() > kMaxPaths) return r.fail("more than 6 paths");
    for (const json::Value& e : v.items()) {
        if (!e.is_object() || !r.only(e, {"kind", "level_db"}, "a path")) return false;
        std::string kind;
        RolePath p;
        if (!r.text(e, "kind", kind)) return false;
        if (!find_path_kind(kind, p.kind)) return r.fail("unknown path kind \"" + kind + "\"");
        if (e.find("level_db") != nullptr) {
            p.has_level = true;
            if (!r.number(e, "level_db", p.level_db)) return false;
        }
        out.push_back(p);
    }
    return true;
}

bool parse_cpu(Reader& r, const json::Value& v, SeedProfile& s, double bar_us) {
    if (!v.is_object() || !r.only(v, {"mode", "bench_us", "eco_us", "q64_us", "q64_eco_us"}, "cpu")) return false;
    std::string mode;
    if (!r.text(v, "mode", mode) || !r.number(v, "bench_us", s.bench_us)) return false;
    if (v.find("eco_us") != nullptr && !r.number(v, "eco_us", s.eco_us)) return false;
    // Secondary, informative: the same bench at 64 frames (the gate is q128).
    if (v.find("q64_us") != nullptr && !r.number(v, "q64_us", s.q64_us)) return false;
    if (v.find("q64_eco_us") != nullptr && !r.number(v, "q64_eco_us", s.q64_eco_us)) return false;
    if (mode == "on") s.mode = PathMode::On;
    else if (mode == "eco") s.mode = PathMode::Eco;
    else if (mode == "gated") s.mode = PathMode::Gated;
    else return r.fail("cpu mode \"" + mode + "\" is not on, eco or gated");
    if (s.mode == PathMode::Eco && !(s.eco_us > 0.0 && s.eco_us <= bar_us))
        return r.fail("an eco profile needs eco_us in (0, the plugin's class bar] (ADR-0011 3.5)");
    return true;
}

// The (hz, db) points of the schema-1 `spectrum`, for the cut rule.
void read_target(const json::Value& profile, ModernTonal& t) {
    const json::Value* sp = profile.find("spectrum");
    const json::Value* hz = sp != nullptr ? sp->find("hz") : nullptr;
    const json::Value* db = sp != nullptr ? sp->find("db") : nullptr;
    if (hz == nullptr || db == nullptr || !hz->is_array() || !db->is_array()) return;
    for (std::size_t i = 0; i < std::min(hz->items().size(), db->items().size()); ++i) {
        TargetPoint p;
        if (hz->items()[i].to_double(p.hz) && db->items()[i].to_double(p.gain_db)) t.target.push_back(p);
    }
}

// The role's high edge is its low-pass (research 2026-12-22, lever 4): under the
// top tone edge it is a real roll-off, at 16 kHz it is the whole range.
void read_lpf(const json::Value& profile, ModernTonal& t) {
    const json::Value* b = profile.find("band_hz");
    double hi = 0.0;
    if (b == nullptr || !b->is_array() || b->items().size() != 2 || !b->items()[1].to_double(hi)) return;
    if (hi > 0.0 && hi < kLpfTopHz) t.lpf_hz = hi;
}

bool parse_extras(const json::Value& v, SeedProfile& s, std::string& error, double bar_us) {
    Reader r("profile \"" + s.profile.id + "\"");
    const json::Value* modern_block = v.find("modern");
    s.role = modern_block != nullptr;
    if (!s.role) {
        for (const char* k : kExtraKeys)
            if (v.find(k) != nullptr) return error = r.what + ": \"" + k + "\" without a modern block", false;
        return true;
    }
    for (const char* k : {"version", "paths", "cpu"})
        if (v.find(k) == nullptr) return error = r.what + ": a role profile needs \"" + k + "\"", false;
    double version = 1.0;
    const bool ok = r.number(v, "version", version) && parse_modern_block(*modern_block, s.tonal, error) &&
                    parse_paths(r, *v.find("paths"), s.role_paths) && parse_cpu(r, *v.find("cpu"), s, bar_us);
    if (!ok) {
        if (error.empty()) error = r.error;
        return false;
    }
    s.version = static_cast<int>(version);
    // Optional: the Master's glue stage (glue.h). Not a Track key.
    if (const json::Value* g = v.find("glue")) {
        if (!parse_glue_block(*g, s.glue, error)) return error = r.what + ": " + error, false;
    }
    read_target(v, s.tonal);
    read_lpf(v, s.tonal);
    if (!validate(s.tonal, error)) return error = r.what + ": " + error, false;
    return true;
}

}  // namespace

PathSet resolve_paths(const SeedProfile& p) {
    PathSet set;
    if (p.mode == PathMode::Gated) return set;
    for (const RolePath& rp : p.role_paths) {
        PathSpec spec = make_path(rp.kind, PathUse::AsMixed, p.mode == PathMode::Eco);
        if (rp.has_level) spec.level_db = rp.level_db;
        set.paths.push_back(std::move(spec));
    }
    return set;
}

bool parse_seed(std::string_view text, std::vector<SeedProfile>& out, std::string& error) {
    out.clear();
    Reader r("seed");
    json::Value root;
    const json::Value* list = nullptr;
    if (!r.parse(text, root) || !r.only(root, {"schema", "scope", "profiles", "loud_curve"}, "document") ||
        (list = r.array(root, "profiles")) == nullptr) {
        error = r.error;
        return false;
    }
    // The Classic reader gets each profile without the Modern keys and the
    // document as schema 1: it stays the one strict reader of the base fields.
    json::Value stripped = root;
    *stripped.find("schema") = json::Value::integer(kProfileSchema);
    // The Master's `loud_curve` is Modern's alone (seed.h reads it).
    auto& top = stripped.members();
    top.erase(std::remove_if(top.begin(), top.end(), [](const auto& kv) { return kv.first == "loud_curve"; }),
              top.end());
    json::Value* plist = stripped.find("profiles");
    for (json::Value& p : plist->items()) {
        if (!p.is_object()) continue;
        auto& m = p.members();
        m.erase(std::remove_if(m.begin(), m.end(),
                               [](const auto& kv) {
                                   for (const char* k : kExtraKeys)
                                       if (kv.first == k) return true;
                                   return false;
                               }),
                m.end());
    }
    std::string flat;
    // The document's scope picks the class bar; an absent or other scope is the Track's.
    const json::Value* scope = root.find("scope");
    std::string scope_text;
    if (scope != nullptr && scope->is_string()) scope_text = scope->text();
    const double bar_us = scope_text == "master" ? kMasterCpuBarUs : kTrackCpuBarUs;
    if (!json::write(stripped, flat, error)) return false;
    std::vector<Profile> base;
    if (!parse_profiles(flat, base, error)) return false;
    if (base.size() != list->items().size() || base.empty()) {
        error = "seed: the profile count changed while reading";
        return false;
    }
    for (std::size_t i = 0; i < base.size(); ++i) {
        SeedProfile s;
        s.profile = std::move(base[i]);
        if (!parse_extras(list->items()[i], s, error, bar_us)) return out.clear(), false;
        out.push_back(std::move(s));
    }
    // The roles come after the generic profiles: a profile index below the
    // first role is the same one both engines know.
    bool seen_role = false;
    for (const SeedProfile& s : out) {
        if (s.role) seen_role = true;
        else if (seen_role) {
            error = "profile \"" + s.profile.id + "\": a generic profile after a role profile";
            return out.clear(), false;
        }
    }
    return true;
}

}  // namespace sonora::finisher::modern
