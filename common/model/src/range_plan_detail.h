// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the range planners (range_shift.cpp, range_clip_gain.cpp) share:
// finding a target's audio playlist and the member-cap refusal.
#pragma once

#include <string>

#include "sonora/model/model.h"
#include "sonora/model/operations.h"

namespace sonora::model::range_detail {

// Empty, with `out` set, when `track` is an audio track with its active
// playlist; else the refusal.
inline std::string audio_playlist(const Snapshot& s, Id track, const Playlist*& out) {
    out = nullptr;
    if (s.edit == nullptr) return "track " + std::to_string(track) + " is not in the session";
    for (const auto& t : s.edit->tracks) {
        if (t->id != track) continue;
        if (t->kind == TrackKind::Midi) return t->name + " is a MIDI track";
        for (const auto& p : t->playlists) {
            if (p->id == t->active_playlist) out = p.get();
        }
        if (out == nullptr) return t->name + " has no active playlist";
        return {};
    }
    return "track " + std::to_string(track) + " is not in the session";
}

inline std::string too_many(std::size_t members) {
    return "the range holds " + std::to_string(members) + " edits, more than the " +
           std::to_string(kMaxCompoundMembers) + " one undo step can hold";
}

}  // namespace sonora::model::range_detail
