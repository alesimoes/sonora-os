// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/plugin_insert_counts.h"

#include <algorithm>

#include "sonora/state_publisher.h"

namespace sonora {

namespace {

uint32_t saturate(uint64_t n) { return static_cast<uint32_t>(std::min<uint64_t>(n, UINT32_MAX)); }

}  // namespace

std::vector<TrackPluginCounts> gather_plugin_counts(const PluginCounts* counts,
                                                    const model::Snapshot& doc,
                                                    std::size_t track_count) {
    std::vector<TrackPluginCounts> out(track_count);
    if (counts == nullptr || !doc.edit) return out;
    const auto& tracks = doc.edit->tracks;
    for (std::size_t t = 0; t < track_count && t < tracks.size(); ++t) {
        TrackPluginCounts& c = out[t];
        c.touches_lost = saturate(counts->touches_lost(tracks[t]->id));
        for (const model::Insert& in : tracks[t]->inserts) {
            if (in.slot >= api::kInsertSlots) continue;
            c.work_refused[in.slot] = saturate(counts->work_refused(in.id));
            c.touches_unmapped[in.slot] = saturate(counts->param_unmapped(in.id));
        }
    }
    return out;
}

void publish_plugin_counts(const std::vector<TrackPluginCounts>& counts, StatePublisher& out) {
    for (std::size_t t = 0; t < counts.size(); ++t) {
        const auto track = static_cast<uint32_t>(t);
        for (uint32_t k = 0; k < api::kInsertSlots; ++k) {
            out.set_insert_work_refused(track, k, counts[t].work_refused[k]);
            out.set_insert_touches_unmapped(track, k, counts[t].touches_unmapped[k]);
        }
        out.set_track_touches_lost(track, counts[t].touches_lost);
    }
}

}  // namespace sonora
