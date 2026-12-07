// SPDX-License-Identifier: GPL-3.0-or-later
#include "unused_tracks.h"

#include <algorithm>

namespace sonora::ui {

namespace {

template <class Playlists>
bool any_clip(const Playlists& playlists) {
    return std::any_of(playlists.begin(), playlists.end(),
                       [](const auto& p) { return p != nullptr && !p->regions.empty(); });
}

}  // namespace

std::vector<int> unused_track_rows(const model::EditState& edit, const std::vector<bool>& armed) {
    std::vector<int> rows;
    for (std::size_t i = 0; i < edit.tracks.size(); ++i) {
        const model::TrackEdit& t = *edit.tracks[i];
        const bool used = (i < armed.size() && armed[i]) || any_clip(t.playlists) ||
                          any_clip(t.midi_playlists) || !t.sends.empty() || !t.automation.empty();
        if (!used) rows.push_back(static_cast<int>(i));
    }
    return rows;
}

bool unused_track_ticked(const model::TrackEdit& t, const model::TrackMix* mix) {
    return t.inserts.empty() && (mix == nullptr || mix->monitor != model::MonitorMode::Input);
}

}  // namespace sonora::ui
