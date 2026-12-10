// SPDX-License-Identifier: GPL-3.0-or-later
//
// The session the range planner tests share: N mono tracks, one long
// synthetic source, regions placed by the test. No audio is read.
#pragma once

#include <string>
#include <vector>

#include "model_test.h"
#include "sonora/model/session_file.h"

namespace range_rig {

using namespace sonora::model;
using namespace model_test;

struct Rig {
    History h{new_session(settings())};
    std::vector<Id> tracks;
    Id source = 0;
    explicit Rig(int n) {
        Ids ids(h.current());
        std::string e;
        for (int i = 0; i < n; ++i) {
            const AddTrack t = add_track(ids, "T" + std::to_string(i));
            h.apply(t, e);
            tracks.push_back(t.track);
        }
        const AddSource src = add_source(ids, 1000000);
        h.apply(src, e);
        source = src.source.id;
    }
    // A region on track `i` at [position, position + length), its source
    // read from `position` so a moved part is recognisable by its offset.
    Id place(std::size_t i, Frames position, Frames length) {
        Ids ids(h.current());
        PlaceRegion op;
        op.playlist = h.current().edit->tracks[i]->active_playlist;
        op.region = region(ids(), source, position, length, position);
        std::string e;
        return h.apply(op, e) ? op.region.id : 0;
    }
    // A MIDI track appended after the audio ones; its id.
    Id add_midi() {
        Ids ids(h.current());
        AddTrack keys;
        keys.track = ids();
        keys.playlist = ids();
        keys.name = "Keys";
        keys.playlist_name = "Keys.01";
        keys.kind = TrackKind::Midi;
        keys.channels = 0;
        std::string e;
        return h.apply(keys, e) ? keys.track : 0;
    }
    const Playlist& playlist(std::size_t i) const { return playlist_of(h.current(), i); }
    std::string bytes() const {
        std::string out, error;
        serialize(h.current(), WriteInfo{"test", 1}, out, error);
        return out;
    }
};

}  // namespace range_rig
