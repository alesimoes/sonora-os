// SPDX-License-Identifier: GPL-3.0-or-later
//
// A RoleProfiler whose target is the role profile's stored spectrum instead of
// a finished render (plan finisher.role_rack, L1). MixRoleProfiler needs the
// finished strip as audio; Learn as a tool step has only the role's stem and
// the profile, so the target comes from the profile's (hz, dB) points: a
// curve relative to pink noise, i.e. directly comparable with the 1/6-octave
// band levels of the measurer.
//
// Same convention as MixRoleProfiler: shapes are compared at equal total
// power, so a stem that is simply louder or quieter than the profile is not
// "wrong" in tone. Only request.raw and request.role are read. Offline.
#pragma once

#include <string>
#include <vector>

#include "sonora/analyze/measure/role_profile.h"
#include "sonora/finisher/modern/profile_schema2.h"

namespace sonora::analyze {

class StoredTargetProfiler final : public measure::RoleProfiler {
public:
    // `target`: the profile's spectrum points, hz ascending (at least 2).
    // The curve is linear in dB over log frequency and held at both ends.
    explicit StoredTargetProfiler(std::vector<finisher::modern::TargetPoint> target)
        : target_(std::move(target)) {}

    bool profile(const measure::RoleProfileRequest& request, measure::MeasureReport& out,
                 std::string& error) override;

    double target_db_at(double hz) const;

private:
    std::vector<finisher::modern::TargetPoint> target_;
};

}  // namespace sonora::analyze
