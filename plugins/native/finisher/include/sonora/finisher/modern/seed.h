// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Modern engine's profile data (ADR-0356 section 11): data/*.json, its
// own files, never the Classic copy in data/classic. Today the seed is the
// same schema-1 data as Classic, so Modern sounds like Classic until the
// Modern stages ship (test_engine's placeholder-equivalence check marks
// the day they part). Control threads only: it parses and allocates.
#pragma once

#include <string_view>
#include <vector>

#include "sonora/finisher/modern/paths.h"
#include "sonora/finisher/profile.h"

namespace sonora::finisher::modern {

std::string_view seed_profiles_json(Variant scope);

// Parsed once. Empty only if the embedded seed is broken, which
// test_engine catches.
const std::vector<Profile>& seed_profiles(Variant scope);

// The parallel paths of each seed profile, in seed_profiles() order, one
// set per profile. Every set is empty today: the seed is schema 1, and the
// role profiles that name path kinds arrive with their own Modern parser
// (plan finisher.role_rack S2). Until then Modern still renders as Classic
// (test_native_finisher_engine's placeholder check).
const std::vector<PathSet>& seed_paths(Variant scope);

}  // namespace sonora::finisher::modern
