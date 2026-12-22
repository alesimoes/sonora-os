// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/finisher/modern/seed.h"

#include <string>

#include "sonora/json/json.h"

namespace sonora::finisher::modern {

namespace {

// A seed that fails any rule yields no profiles, and the processor then runs
// neutral rather than a half-read table; the data tests name the rule.
std::vector<SeedProfile> parse_or_empty(Variant scope) {
    std::vector<SeedProfile> out;
    std::string error;
    if (!parse_seed(seed_profiles_json(scope), out, error)) out.clear();
    return out;
}

std::vector<Profile> profiles_of(const std::vector<SeedProfile>& entries) {
    std::vector<Profile> out;
    for (const SeedProfile& e : entries) out.push_back(e.profile);
    return out;
}

std::vector<PathSet> paths_of(const std::vector<SeedProfile>& entries) {
    std::vector<PathSet> out;
    for (const SeedProfile& e : entries) out.push_back(resolve_paths(e));
    return out;
}

LoudCurve loud_curve_of(Variant scope) {
    LoudCurve out;
    json::Value root;
    json::Error parse_error;
    std::string error;
    if (!json::parse(seed_profiles_json(scope), root, parse_error) || !root.is_object()) return out;
    const json::Value* block = root.find("loud_curve");
    if (block == nullptr || !parse_loud_curve(*block, out, error)) out = LoudCurve{};
    return out;
}

}  // namespace

const LoudCurve& seed_loud_curve(Variant scope) {
    static const LoudCurve master = loud_curve_of(Variant::Master);
    static const LoudCurve track = loud_curve_of(Variant::Track);
    return scope == Variant::Track ? track : master;
}

const std::vector<SeedProfile>& seed_entries(Variant scope) {
    static const std::vector<SeedProfile> master = parse_or_empty(Variant::Master);
    static const std::vector<SeedProfile> track = parse_or_empty(Variant::Track);
    return scope == Variant::Track ? track : master;
}

const std::vector<Profile>& seed_profiles(Variant scope) {
    static const std::vector<Profile> master = profiles_of(seed_entries(Variant::Master));
    static const std::vector<Profile> track = profiles_of(seed_entries(Variant::Track));
    return scope == Variant::Track ? track : master;
}

const std::vector<PathSet>& seed_paths(Variant scope) {
    static const std::vector<PathSet> master = paths_of(seed_entries(Variant::Master));
    static const std::vector<PathSet> track = paths_of(seed_entries(Variant::Track));
    return scope == Variant::Track ? track : master;
}

std::size_t seed_generic_count(Variant scope) {
    std::size_t n = 0;
    for (const SeedProfile& e : seed_entries(scope)) n += e.role ? 0 : 1;
    return n;
}

}  // namespace sonora::finisher::modern
