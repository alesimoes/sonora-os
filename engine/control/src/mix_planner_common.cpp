// SPDX-License-Identifier: GPL-3.0-or-later
#include "mix_planner_common.h"

namespace sonora::planner_detail {

std::vector<Strip> gather_audible(const model::Snapshot& at, const MixAnalysis& analysis,
                                  Role role) {
    std::vector<Strip> v;
    for (const auto& t : at.edit->tracks) {
        if (!is_audio(*t) || classify_track(*at.edit, *t).role != role) continue;
        const model::TrackMix* m = mix_of(at, t->id);
        const TrackAnalysis* a = analysis.find(t->id);
        if (m == nullptr || a == nullptr || m->mute || !a->problem.empty() || a->silent())
            continue;
        v.push_back({t.get(), a, m->gain_db});
    }
    return v;
}

void add_aux(AuxBuilder& aux, const std::string& bus_name, const std::vector<Strip>& members,
             float send_db, const std::string& why, ProcessorSetting proc) {
    std::vector<const model::TrackEdit*> tracks;
    for (const Strip& m : members) tracks.push_back(m.track);
    aux.add(bus_name, tracks, send_db, why, std::move(proc));
}

}  // namespace sonora::planner_detail
