// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/model/track_filters.h"

#include <algorithm>
#include <cmath>

namespace sonora::model {

namespace {

TrackFilter clamp_one(TrackFilter f, float lo, float hi, float fallback) {
    f.freq_hz = std::isfinite(f.freq_hz) ? std::min(hi, std::max(lo, f.freq_hz)) : fallback;
    if (f.slope_db != kFilterSlopeGentle && f.slope_db != kFilterSlopeSteep) {
        f.slope_db = kFilterSlopeGentle;
    }
    return f;
}

std::string one_problem(const TrackFilter& f, const char* name, float lo, float hi,
                        std::string& where) {
    if (!(f.freq_hz >= lo && f.freq_hz <= hi)) {
        where = std::string(name) + ".freq_hz";
        return "must be from " + std::to_string(static_cast<int>(lo)) + " to " +
               std::to_string(static_cast<int>(hi)) + " Hz";
    }
    if (f.slope_db != kFilterSlopeGentle && f.slope_db != kFilterSlopeSteep) {
        where = std::string(name) + ".slope_db";
        return "must be 12 or 24";
    }
    return {};
}

}  // namespace

TrackFilters clamp_track_filters(TrackFilters f) {
    f.hp = clamp_one(f.hp, kHpfMinHz, kHpfMaxHz, kHpfDefaultHz);
    f.lp = clamp_one(f.lp, kLpfMinHz, kLpfMaxHz, kLpfDefaultHz);
    return f;
}

std::string track_filters_problem(const TrackFilters& f, std::string& where) {
    where.clear();
    std::string why = one_problem(f.hp, "hp", kHpfMinHz, kHpfMaxHz, where);
    if (why.empty()) why = one_problem(f.lp, "lp", kLpfMinHz, kLpfMaxHz, where);
    return why;
}

}  // namespace sonora::model
