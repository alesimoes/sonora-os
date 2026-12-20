// SPDX-License-Identifier: GPL-3.0-or-later
//
// The real RoleProfiler (plan finisher.role_rack, A1) behind `sonora-analyze
// role-profile`: a strip's raw signal, its finished version and the full mix
// in, the role's target and the distance to it out.
//
// What the report holds for a role profile:
//   - loudness, stereo, bands.level_db: the raw strip (level re mix = raw
//     integrated LUFS minus the mix's);
//   - bands.gain_db: finished minus raw at equal total power, so a pure
//     tone shape with no level change; target_db = level + gain;
//   - tone: the same difference on the six broad bands (delta = target);
//   - role_targets: raw, finished and target (= finished) of level re mix,
//     crest400, LRA and L/R correlation.
// A1 has no stored target set, so `finished` is required.
#pragma once

#include <string>
#include <vector>

#include "sonora/analyze/measure/role_profile.h"

namespace sonora::analyze::measure {

// A parallel path of the role, measured by removing it: `without` is the
// finished strip rendered with that path removed, over the same sections.
struct PathProbe {
    std::string name;
    MeasureRequest without;
};

// Stem-drop thresholds (LU) for the priority of a path, from the measured
// paths of the reference mix (plan 0b): 1.0 and up Essential, 0.3 Medium,
// 0.1 Cosmetic, under that None. A path whose value comes from a tone effect
// rather than loudness (a grit layer) reads None here by design.
PathPriority priority_of_drop(double stem_drop_lu);

class MixRoleProfiler final : public RoleProfiler {
public:
    bool profile(const RoleProfileRequest& request, MeasureReport& out,
                 std::string& error) override;

    // With path probes: each adds a `paths` entry. level_re_stem_db is
    // estimated by incoherent subtraction (path power = with minus without),
    // so `estimated` is true; -120 stands for "n/a" when the path adds nothing
    // (the stem got louder, or no louder than the 0.05 LU the gate resolves).
    bool profile_with_paths(const RoleProfileRequest& request,
                            const std::vector<PathProbe>& probes, MeasureReport& out,
                            std::string& error);
};

}  // namespace sonora::analyze::measure
