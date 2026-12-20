// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/finisher/modern/seed.h"

#include <string>

namespace sonora::finisher::modern {

namespace {

std::vector<Profile> parse_or_empty(Variant scope) {
    std::vector<Profile> out;
    std::string error;
    // The seed is schema 1 today and the Classic parser is the strict one
    // that reads it; a seed that fails yields no profiles, and the
    // processor then runs neutral rather than a half-read table.
    if (!parse_profiles(seed_profiles_json(scope), out, error)) out.clear();
    return out;
}

}  // namespace

const std::vector<Profile>& seed_profiles(Variant scope) {
    static const std::vector<Profile> master = parse_or_empty(Variant::Master);
    static const std::vector<Profile> track = parse_or_empty(Variant::Track);
    return scope == Variant::Track ? track : master;
}

const std::vector<PathSet>& seed_paths(Variant scope) {
    static const std::vector<PathSet> master(seed_profiles(Variant::Master).size());
    static const std::vector<PathSet> track(seed_profiles(Variant::Track).size());
    return scope == Variant::Track ? track : master;
}

}  // namespace sonora::finisher::modern
