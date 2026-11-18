// SPDX-License-Identifier: GPL-3.0-or-later
#include "clip_edges.h"

namespace sonora::ui {

using model::Frames;

std::optional<Frames> clip_edge_after(const std::vector<const model::Playlist*>& lists,
                                      Frames from) {
    std::optional<Frames> best;
    const auto take = [&](Frames f) {
        if (f > from && (!best || f < *best)) best = f;
    };
    for (const model::Playlist* p : lists) {
        if (p == nullptr) continue;
        for (const model::Region& r : p->regions) {
            take(r.position);
            take(r.position + r.length);
        }
    }
    return best;
}

std::optional<Frames> clip_edge_before(const std::vector<const model::Playlist*>& lists,
                                       Frames from) {
    std::optional<Frames> best;
    const auto take = [&](Frames f) {
        if (f < from && (!best || f > *best)) best = f;
    };
    for (const model::Playlist* p : lists) {
        if (p == nullptr) continue;
        for (const model::Region& r : p->regions) {
            take(r.position);
            take(r.position + r.length);
        }
    }
    return best;
}

}  // namespace sonora::ui
