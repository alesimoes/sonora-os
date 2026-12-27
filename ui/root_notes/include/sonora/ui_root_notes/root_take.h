// SPDX-License-Identifier: GPL-3.0-or-later
//
// The raw take of a track (ADR-0413 section 3): the regions of its playing
// playlist straight from the session's files, mono, on the session's timeline.
// Not a bounce: a DI track is usually muted, and the inserts would colour it.
#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

#include "sonora/model/model.h"

namespace sonora::ui_root_notes {

struct TakeClip {
    std::string wav;
    std::int64_t from = 0, length = 0;   // in the file
    std::int64_t at = 0;                 // session frame
    std::vector<std::uint16_t> channels;  // of the file, averaged
    double share = 1.0;                  // of the region, whose other channels are other files
};

struct Take {
    std::uint32_t rate = 48000;   // the session's
    std::int64_t length = 0;
    std::vector<TakeClip> clips;
};

// An audio track with something to hear, that a map can be made from.
struct TakeTrack {
    model::Id id = 0;
    std::string name;
};
std::vector<TakeTrack> take_tracks(const model::Snapshot& session);
// The one to offer for a guitar on `track`: a "DI" named after it, any "DI",
// else itself, else the first. -1 for an empty list.
int suggested_track(const std::vector<TakeTrack>& tracks, model::Id track, const std::string& track_name);

// Copied out of the session, so the reading can be on another thread.
bool plan_take(const model::Snapshot& session, const std::string& folder, model::Id track, Take& out, std::string& why);
// False with `why`; or cancelled, with "".
bool read_take(const Take& take, std::vector<float>& mono, std::string& why, const std::atomic<bool>* cancel = nullptr);

}  // namespace sonora::ui_root_notes
