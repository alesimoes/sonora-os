// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the mix planners (gain, buses, parallel, space) share: which tracks
// count as audible members of a role, the aux-building shorthand, and small
// rounding and parameter helpers. Private to the module.
#pragma once

#include <cmath>
#include <string>
#include <vector>

#include "mix_planner_inserts.h"
#include "sonora/mix_planner.h"

namespace sonora::planner_detail {

inline const model::TrackMix* mix_of(const model::Snapshot& s, model::Id track) {
    return s.mix.find(track);
}

inline bool is_audio(const model::TrackEdit& t) {
    return t.kind == model::TrackKind::Audio && t.channels > 0;
}

inline double round_half(double v) { return std::round(v * 2.0) / 2.0; }

inline model::ParamValue pv(const char* key, float value) { return model::ParamValue{key, value}; }

// An audio track of a role that can be planned for: measured, not silent, not
// muted.
struct Strip {
    const model::TrackEdit* track;
    const TrackAnalysis* a;
    double gain_db;
};

std::vector<Strip> gather_audible(const model::Snapshot& at, const MixAnalysis& analysis,
                                  Role role);

// AuxBuilder::add over the tracks of `members`.
void add_aux(AuxBuilder& aux, const std::string& bus_name, const std::vector<Strip>& members,
             float send_db, const std::string& why, ProcessorSetting proc);

}  // namespace sonora::planner_detail
