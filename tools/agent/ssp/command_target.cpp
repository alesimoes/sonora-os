// SPDX-License-Identifier: GPL-3.0-or-later
#include "command_target.h"

#include "track_plan.h"

namespace sonora::agent::ssp {

bool track_index_of(const model::Snapshot& session, const std::string& target, int32_t& index,
                    std::string& why) {
    model::Id id = 0;
    if (parse_object_id(target, "trk", id)) {
        const auto& tracks = session.edit->tracks;
        for (std::size_t i = 0; i < tracks.size() && i <= INT32_MAX; ++i) {
            if (tracks[i]->id != id) continue;
            index = static_cast<int32_t>(i);
            return true;
        }
    }
    why = "target \"" + target + "\" is not a track of this session; read it from ssp://session";
    return false;
}

}  // namespace sonora::agent::ssp
