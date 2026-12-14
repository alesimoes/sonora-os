// SPDX-License-Identifier: GPL-3.0-or-later
#include "pitch_tuned_tracks.h"

#include "model_access.h"

namespace sonora::ui {

model::Id tuned_region(const model::Snapshot& session, int track, model::Id selected,
                       const TunedSource& tuned) {
    const auto& tracks = session.edit->tracks;
    if (track < 0 || track >= static_cast<int>(tracks.size())) return kNoId;
    const model::TrackEdit* t = tracks[static_cast<std::size_t>(track)].get();
    if (t->kind != model::TrackKind::Audio) return kNoId;
    const model::Playlist* p = active_playlist(t);
    if (p == nullptr) return kNoId;
    model::Id first = kNoId;
    for (const model::Region& r : p->regions) {
        if (r.channels.empty()) continue;
        const model::Source* src = session.sources->find(r.channels[0].source);
        if (src == nullptr || !tuned(src->path)) continue;
        if (selected == kNoId || r.id == selected) return r.id;
        if (first == kNoId) first = r.id;
    }
    return first;
}

std::vector<int> tuned_tracks(const model::Snapshot& session, const TunedSource& tuned) {
    std::vector<int> out;
    const int n = static_cast<int>(session.edit->tracks.size());
    for (int i = 0; i < n; ++i) {
        if (tuned_region(session, i, kNoId, tuned) != kNoId) out.push_back(i);
    }
    return out;
}

}  // namespace sonora::ui
