// SPDX-License-Identifier: GPL-3.0-or-later
//
// Aux buses in mix groups, and bus colours (session format 38): a group holds
// tracks and buses, a move on either reaches the other, a removed bus leaves
// its groups, and the session file, the op codec and a version 37 file.
#include <string>

#include "model_test.h"
#include "sonora/model/groups.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/session_file.h"

using namespace model_test;

namespace {

struct Rig {
    History h{new_session(settings())};
    Id track = 0;
    Id bus = 0;
    Id group = 0;
};

int build(Rig& r) {
    Ids ids(r.h.current());
    AddTrack t = add_track(ids, "Gtr L");
    r.track = t.track;
    CHECK_APPLY(r.h, t);
    AddBus b;
    b.bus = ids();
    b.name = "Gtr Bus";
    r.bus = b.bus;
    CHECK_APPLY(r.h, b);
    r.group = ids();
    SetGroup g;
    g.group = r.group;
    g.name = "Guitarras";
    g.members = {r.track, r.bus};
    g.attrs = kGroupVolume | kGroupMute | kGroupSolo;
    CHECK_APPLY(r.h, g);
    return 0;
}

int test_follow_both_ways() {
    Rig r;
    if (build(r) != 0) return 1;
    TrackMix t = *r.h.current().mix.find(r.track);
    t.gain_db = -6.0f;
    t.mute = true;
    const std::vector<BusMix> buses = group_follow_buses(r.h.current(), t);
    CHECK(buses.size() == 1 && buses[0].bus == r.bus);
    CHECK(buses[0].gain_db == -6.0f && buses[0].mute);

    BusMix b = *r.h.current().mix.find_bus(r.bus);
    b.gain_db = -3.0f;
    b.solo = true;
    const GroupFollow f = group_follow_from_bus(r.h.current(), b);
    CHECK(f.buses.empty());
    CHECK(f.tracks.size() == 1 && f.tracks[0].track == r.track);
    CHECK(f.tracks[0].gain_db == -3.0f && f.tracks[0].solo);
    return 0;
}

int test_colour_and_file() {
    Rig r;
    if (build(r) != 0) return 1;
    std::string plain, error;
    CHECK(serialize(r.h.current(), WriteInfo{"test", 1}, plain, error));
    CHECK(plain.find("\"colour\": 5") == std::string::npos);
    CHECK_APPLY(r.h, (SetBusColour{r.bus, 5}));
    CHECK(r.h.current().edit->buses[0].colour == 5);
    std::string file;
    CHECK(serialize(r.h.current(), WriteInfo{"test", 1}, file, error));
    Loaded loaded;
    LoadError le;
    CHECK(deserialize(file, loaded, le));
    CHECK(loaded.snapshot.edit->buses[0].colour == 5);
    CHECK(loaded.snapshot.edit->groups == r.h.current().edit->groups);
    std::string old = file;
    const std::size_t at = old.find("\"sonora_session\": 38");
    CHECK(at != std::string::npos);
    old.replace(at, 20, "\"sonora_session\": 37");
    CHECK(!deserialize(old, loaded, le));
    WindowParts parts;
    CHECK(encode_window(r.h, parts, error));
    std::optional<History> window;
    CHECK(decode_window(parts, window, error));
    CHECK(window && window->current() == r.h.current());
    CHECK(r.h.undo());
    CHECK(r.h.current().edit->buses[0].colour == kNoBusColour);
    CHECK(!r.h.apply(SetBusColour{r.bus, kColours}, error));
    CHECK(!r.h.apply(SetBusColour{r.track, 1}, error));
    return 0;
}

int test_removed_bus_leaves() {
    Rig r;
    if (build(r) != 0) return 1;
    CHECK_APPLY(r.h, (RemoveBus{r.bus}));
    CHECK(r.h.current().edit->groups.empty());   // a group of one goes
    CHECK(r.h.undo());
    CHECK(r.h.current().edit->groups.size() == 1);
    return 0;
}

}  // namespace

int main() {
    if (test_follow_both_ways() != 0) return 1;
    if (test_colour_and_file() != 0) return 1;
    if (test_removed_bus_leaves() != 0) return 1;
    return 0;
}
