// SPDX-License-Identifier: GPL-3.0-or-later
//
// Role profiles (plan finisher.role_rack, 0b and 11b): from a strip's raw
// signal, its finished version and the full mix, the role's target and the
// distance to it, as a kind = RoleProfile report. Its bands carry the
// target curve, the suggested gain and the bands where the role may only
// be cut. The rack's `adapt` and `reference` blocks are written from it.
#pragma once

#include <string>

#include "sonora/analyze/measure/measure.h"
#include "sonora/analyze/measure/measure_report.h"

namespace sonora::analyze::measure {

struct RoleProfileRequest {
    std::string role;          // a catalogue role id, e.g. "guitar_base"
    MeasureRequest raw;
    MeasureRequest finished;   // may be empty: then the stored target is used
    MeasureRequest mix;
};

class RoleProfiler {
public:
    virtual ~RoleProfiler() = default;

    virtual bool profile(const RoleProfileRequest& request, MeasureReport& out,
                         std::string& error) = 0;
};

}  // namespace sonora::analyze::measure
