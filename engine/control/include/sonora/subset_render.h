// SPDX-License-Identifier: GPL-3.0-or-later
//
// The render copy of a subset or a solo of strips (plan finisher.role_rack
// §11b, G1; ssp/1 proposed render.subset and render.solo): a value built
// from the snapshot, played by the offline bounce as any other copy. The
// document is never touched and nothing here runs on the audio thread.
//
// What a subset plays, stated once so the tools and the tests agree:
//  - a track ("trk:<id>") plays through its own output path, as in the mix;
//  - a bus ("bus:<id>") selects every track whose output path reaches it,
//    the same set mix.bounce source=outputs takes (a track that only sends
//    to it is not selected by it);
//  - the selected tracks are soloed (stem_snapshot()), so every other track
//    is silent and the buses their sends and outputs reach play them;
//  - sends: Include keeps every send of the selected tracks; Private keeps
//    only those to a bus nothing outside the selection feeds (the strip's
//    own parallel paths) and mutes the sends to a shared bus (a room);
//    Exclude mutes every send of the selected tracks;
//  - mute: with ignore_mute a selected track plays even when its strip is
//    muted (the contribution is asked for, not the mix's current state); a
//    bus's mute and a VCA's still apply, as they do to the mix.
#pragma once

#include <string>
#include <vector>

#include "sonora/model/model.h"

namespace sonora {

enum class SubsetSends { Include, Private, Exclude };

struct SubsetRequest {
    std::vector<std::string> strips;   // "trk:<id>" or "bus:<id>"
    SubsetSends sends = SubsetSends::Include;
    bool ignore_mute = true;
};

// "trk:12" or "bus:3": the id and which kind; false for anything else.
bool parse_strip_ref(const std::string& ref, model::Id& id, bool& is_bus);

// render.solo: one strip; include_room keeps the sends to shared buses.
SubsetRequest solo_request(const std::string& strip, bool include_room);

// The selected tracks, in track order, without repeats. False, `why` set,
// for a malformed or unknown strip, or a selection that plays nothing.
bool subset_tracks(const model::Snapshot& snapshot, const SubsetRequest& request,
                   std::vector<model::Id>& tracks, std::string& why);

// The copy the offline bounce plays for `request`.
bool subset_render_snapshot(const model::Snapshot& snapshot, const SubsetRequest& request,
                            model::Snapshot& out, std::string& why);

// [start_s, end_s) in seconds to frames at the session's rate; false when
// the range is empty or not finite.
bool subset_range_frames(const model::Snapshot& snapshot, double start_s, double end_s,
                         model::Frames& start, model::Frames& end, std::string& why);

}  // namespace sonora
