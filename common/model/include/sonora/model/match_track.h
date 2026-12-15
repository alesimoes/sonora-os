// SPDX-License-Identifier: GPL-3.0-or-later
//
// The track that plays a rendered match file (ADR-0379 §6). The engine's
// proposal and the UI's Apply both build it here, so the two plans cannot
// drift on the region's position, the names or the source format.
#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "sonora/model/operations.h"

namespace sonora::model {

inline constexpr const char* kMatchTrackName = "Gtr Match";

// The rendered file as its header says.
struct MatchFile {
    std::string path;         // relative to the session folder
    std::string track_name;   // empty: kMatchTrackName
    std::uint16_t channels = 2;
    Frames length = 0;
    Frames position = 0;      // where the render began on the timeline
    bool floating = true;     // false: 16 or 24-bit integer
};

struct MatchTrackOps {
    AddTrack track;
    AddSource source;
    PlaceRegion region;
};

// Ids are taken in the order track, playlist, source, region.
MatchTrackOps match_track_ops(const MatchFile& file, const std::function<Id()>& next_id);

}  // namespace sonora::model
