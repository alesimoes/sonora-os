// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Modern seed file's reader (ADR-0356 sections 11.2 and 11.4; plan
// finisher.role_rack S2). A seed profile is either a schema-1 profile as
// the Classic parser reads it, or a ROLE profile: the same schema-1 fields
// plus
//
//   "version": 1,                      // shipped profiles are immutable per version
//   "modern":  {...},                  // the schema-2 block (profile_schema2.h)
//   "paths":   [{"kind": "voice_smash", "level_db": -8.0}],   // level optional
//   "cpu":     {"mode": "eco", "bench_us": 181.0, "eco_us": 115.0}
//
// `paths` name kinds of the catalogue (path_kinds.h). `cpu` is the ADR-0011
// section 3.5 gate, from tests/bench_paths.cpp --roles 128 (class C: p99.9
// <= 150 us at q128, ADR-0011 section 4; Track Finisher + paths, 48 kHz,
// stereo). Optional `q64_us` / `q64_eco_us`: the 64-frame run, informative:
//   on     the paths as mixed fit the class;
//   eco    only the eco variant fits (Neural Tube -> Saturator): the profile
//          ships with its paths built eco, nothing more costly is reachable;
//   gated  not even eco fits: the profile's paths are NOT built, so they are
//          not installed until a cheaper variant meets the class.
// Only this Modern reader knows these keys. The Classic parser stays strict
// and frozen: the keys are stripped from a copy before it reads the rest, so
// data/classic can never carry them and Classic never reads this file.
// Control threads only: it parses and allocates.
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "sonora/finisher/classic/config.h"
#include "sonora/finisher/modern/glue.h"
#include "sonora/finisher/modern/path_kinds.h"
#include "sonora/finisher/modern/profile_schema2.h"
#include "sonora/finisher/profile.h"

namespace sonora::finisher::modern {

enum class PathMode { On, Eco, Gated };

// The CPU bar a profile is gated against is its plugin's class, not one
// shared figure (ADR-0011 3.5, p99.9 at q128, 48 kHz, stereo): the Track is
// class C (150 us), the Master is the whole mastering console, class D
// (400 us). The Track bar is never loosened for the Master or the reverse.
constexpr double kTrackCpuBarUs = 150.0;
constexpr double kMasterCpuBarUs = 400.0;
constexpr double cpu_bar_us(Variant v) { return v == Variant::Master ? kMasterCpuBarUs : kTrackCpuBarUs; }

struct RolePath {
    PathKind kind = PathKind::VoiceSmash;
    bool has_level = false;
    double level_db = 0.0;
};

struct SeedProfile {
    GlueSpec glue;  // the Master's glue stage (glue.h); not present = none
    Profile profile;
    bool role = false;  // carries a `modern` block
    int version = 1;
    ModernTonal tonal;
    std::vector<RolePath> role_paths;
    PathMode mode = PathMode::On;
    double bench_us = 0.0;
    double eco_us = 0.0;  // 0 = not applicable
    // The 64-frame figures, informative only (plan S2b); the gate reads the
    // q128 ones above (ADR-0011 section 4).
    double q64_us = 0.0, q64_eco_us = 0.0;
};

// The paths this profile runs: empty when gated; eco kinds when `eco`.
PathSet resolve_paths(const SeedProfile& p);

// Reads a seed document (schema 1 or 2), validates every role against the
// schema-2 rules, and returns false with the profile id and the rule.
bool parse_seed(std::string_view text, std::vector<SeedProfile>& out, std::string& error);

}  // namespace sonora::finisher::modern
