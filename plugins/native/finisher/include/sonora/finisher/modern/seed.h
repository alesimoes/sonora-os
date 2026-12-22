// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Modern engine's profile data (ADR-0356 section 11): data/*.json, its
// own files, never the Classic copy in data/classic. The Track seed is the
// seven generic profiles (schema 1, equal to Classic's) followed by the
// role profiles (schema 2: tonal rules, parallel paths, the CPU gate;
// role_profiles.h). The Master seed is schema 1 and equals Classic's.
// Control threads only: it parses and allocates.
#pragma once

#include <string_view>
#include <vector>

#include "sonora/finisher/modern/paths.h"
#include "sonora/finisher/modern/role_profiles.h"
#include "sonora/finisher/profile.h"

namespace sonora::finisher::modern {

std::string_view seed_profiles_json(Variant scope);

// Parsed once. Empty only if the embedded seed is broken, which
// test_native_finisher_engine and _roles catch.
const std::vector<SeedProfile>& seed_entries(Variant scope);
const std::vector<Profile>& seed_profiles(Variant scope);

// The parallel paths of each seed profile, in seed_profiles() order, one
// set per profile: empty for a generic profile and for a role whose CPU gate
// is `gated`.
const std::vector<PathSet>& seed_paths(Variant scope);

// How many leading profiles are generic (the ones Classic also has); the
// roles follow, and the Track `role` parameter indexes them.
std::size_t seed_generic_count(Variant scope);

// The Master's Loudness stage calibration, the seed's top-level `loud_curve`
// (ADR-0356 section 16). Not `present` for the Track, and for a block that
// fails its rules (test_native_finisher_modern_loudness_* names the rule).
const LoudCurve& seed_loud_curve(Variant scope);

// The Master's Tone stage map, the seed's top-level `tone_curve` (ADR-0356
// section 17). Not `present` for the Track or for a block that breaks its
// rules (test_native_finisher_modern_tone_stage names the rule).
const ToneCurve& seed_tone_curve(Variant scope);

}  // namespace sonora::finisher::modern
