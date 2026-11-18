// SPDX-License-Identifier: GPL-3.0-or-later
//
// Overlapping groups (ADR-0287): SetGroup accepts a track already in another
// group and still refuses the rest; deleting a shared track leaves every
// group; and what a move on the leader does to peers reached through more
// than one group (one hop, one value per peer, Absolute wins, session order,
// the same result every time).
#include <algorithm>

#include "model_test.h"
#include "sonora/model/groups.h"

using namespace model_test;

namespace {

constexpr int kTracks = 5;

// Tracks T1..T5; Drums = T1 T2 T3 (relative), Pair = T3 T4 (absolute when
// asked), so T3 is the shared one.
struct Rig {
    History h{new_session(settings())};
    Id t[kTracks] = {};
    Id drums = 0;
    Id pair = 0;
};

SetGroup make_group(Id id, std::vector<Id> members, std::uint8_t attrs, bool relative = true) {
    SetGroup g;
    g.group = id;
    g.name = "G" + std::to_string(id);
    g.members = std::move(members);
    g.attrs = attrs;
    g.relative = relative;
    return g;
}

int build(Rig& r, bool pair_relative = true,
          std::uint8_t attrs = kGroupVolume | kGroupMute | kGroupSolo) {
    Ids ids(r.h.current());
    for (int i = 0; i < kTracks; ++i) {
        AddTrack a = add_track(ids, "T" + std::to_string(i + 1));
        r.t[i] = a.track;
        CHECK_APPLY(r.h, a);
    }
    r.drums = r.h.current().next_id;
    CHECK_APPLY(r.h, make_group(r.drums, {r.t[0], r.t[1], r.t[2]}, attrs));
    r.pair = r.h.current().next_id;
    CHECK_APPLY(r.h, make_group(r.pair, {r.t[3], r.t[2]}, attrs, pair_relative));
    return 0;
}

bool refused(History& h, const Operation& op, const char* says) {
    const Snapshot before = h.current();
    std::string error;
    if (h.apply(op, error)) {
        std::fprintf(stderr, "  applied, expected \"%s\"\n", says);
        return false;
    }
    return mentions(error, says) && h.current() == before;
}

TrackMix mix_of(const Snapshot& s, Id t) { return *s.mix.find(t); }

int set_gain(Rig& r, Id t, float db) {
    TrackMix m = mix_of(r.h.current(), t);
    m.gain_db = db;
    CHECK_APPLY(r.h, SetMix{m});
    return 0;
}

const TrackMix* in(const std::vector<TrackMix>& out, Id t) {
    const auto at = std::find_if(out.begin(), out.end(), [&](const TrackMix& m) { return m.track == t; });
    return at == out.end() ? nullptr : &*at;
}

int test_shared_member_accepted_rest_refused() {
    Rig r;
    if (build(r) != 0) return 1;
    CHECK(r.h.current().edit->groups.size() == 2);
    const Id id = r.h.current().next_id;
    CHECK(refused(r.h, make_group(id, {r.t[2]}, kGroupMute), "at least two"));
    CHECK(refused(r.h, make_group(id, {r.t[2], r.t[2]}, kGroupMute), "listed twice"));
    CHECK(refused(r.h, make_group(id, {r.t[2], 99999}, kGroupMute), "does not exist"));
    CHECK(refused(r.h, make_group(id, {r.t[2], r.t[4]}, 0), "attrs"));
    SetGroup bad = make_group(id, {r.t[2], r.t[4]}, kGroupMute);
    bad.name = "\xff";
    CHECK(refused(r.h, bad, "UTF-8"));
    // A third group on the shared track, and editing one to take in another
    // group's member, are both fine.
    CHECK_APPLY(r.h, make_group(id, {r.t[2], r.t[4], r.t[0]}, kGroupMute));
    CHECK_APPLY(r.h, make_group(r.pair, {r.t[3], r.t[2], r.t[1]}, kGroupVolume));
    CHECK(r.h.current().edit->groups.size() == 3);
    return 0;
}

int test_delete_shared_track_one_step() {
    Rig r;
    if (build(r) != 0) return 1;
    const auto before = r.h.current().edit->groups;
    // T3 leaves Drums (two left) and Pair (one left: dropped), in one step.
    CHECK_APPLY(r.h, (RemoveTrack{r.t[2]}));
    const auto& after = r.h.current().edit->groups;
    CHECK(after.size() == 1 && after[0].id == r.drums);
    CHECK((after[0].members == std::vector<Id>{r.t[0], r.t[1]}));
    CHECK(r.h.undo());
    CHECK(r.h.current().edit->groups == before);
    return 0;
}

int test_relative_twice_adds_once() {
    Rig r;
    if (build(r) != 0) return 1;
    if (set_gain(r, r.t[2], -10.0f) != 0) return 1;
    // T1 joins Pair, so a move on T1 reaches T3 through both groups.
    CHECK_APPLY(r.h, make_group(r.pair, {r.t[3], r.t[2], r.t[0]}, kGroupVolume | kGroupMute));
    TrackMix a = mix_of(r.h.current(), r.t[0]);
    a.gain_db += 3.0f;
    const std::vector<TrackMix> out = group_follow(r.h.current(), a);
    CHECK(in(out, r.t[2]) != nullptr && in(out, r.t[2])->gain_db == -7.0f);
    CHECK(in(out, r.t[1]) != nullptr && in(out, r.t[3]) != nullptr);
    CHECK(in(out, r.t[0]) == nullptr && in(out, r.t[4]) == nullptr);
    CHECK(peer_volume_mode(*r.h.current().edit, r.t[0], r.t[2]) == VolumeMode::Relative);
    return 0;
}

int test_absolute_wins() {
    Rig r;
    if (build(r, false) != 0) return 1;
    CHECK_APPLY(r.h, make_group(r.pair, {r.t[3], r.t[2], r.t[0]}, kGroupVolume, false));
    CHECK(set_gain(r, r.t[2], -10.0f) == 0);
    CHECK(set_gain(r, r.t[1], -20.0f) == 0);
    const EditState& e = *r.h.current().edit;
    CHECK(peer_volume_mode(e, r.t[0], r.t[2]) == VolumeMode::Absolute);
    CHECK(peer_volume_mode(e, r.t[0], r.t[1]) == VolumeMode::Relative);
    TrackMix a = mix_of(r.h.current(), r.t[0]);
    const float from = a.gain_db;
    a.gain_db = from - 4.0f;
    const std::vector<TrackMix> out = group_follow(r.h.current(), a);
    CHECK(in(out, r.t[2])->gain_db == a.gain_db);   // Absolute: the leader's value
    CHECK(in(out, r.t[1])->gain_db == -24.0f);      // Drums only: relative
    CHECK(group_follow_gain(VolumeMode::Absolute, -10.0f, from, a.gain_db) == a.gain_db);
    CHECK(group_follow_gain(VolumeMode::Relative, -10.0f, 0.0f, -4.0f) == -14.0f);
    return 0;
}

int test_mute_solo_union() {
    Rig r;
    if (build(r) != 0) return 1;
    // T3 leads: Drums brings T1 T2, Pair brings T4; T5 is in neither.
    TrackMix a = mix_of(r.h.current(), r.t[2]);
    a.mute = true;
    a.solo = true;
    const std::vector<TrackMix> out = group_follow(r.h.current(), a);
    CHECK(out.size() == 3);
    for (const TrackMix& m : out) CHECK(m.mute && m.solo);
    CHECK(in(out, r.t[4]) == nullptr);
    return 0;
}

int test_one_hop() {
    Rig r;
    if (build(r) != 0) return 1;
    // T1 is only in Drums: T3 follows, T4 (T3's other group) does not.
    const std::vector<Id> peers = group_peers(*r.h.current().edit, r.t[0], kGroupMute);
    CHECK((peers == std::vector<Id>{r.t[1], r.t[2]}));
    TrackMix a = mix_of(r.h.current(), r.t[0]);
    a.mute = true;
    const std::vector<TrackMix> out = group_follow(r.h.current(), a);
    CHECK(out.size() == 2 && in(out, r.t[3]) == nullptr);
    return 0;
}

int test_suspended_ignored() {
    Rig r;
    if (build(r) != 0) return 1;
    SetGroup off = make_group(r.drums, {r.t[0], r.t[1], r.t[2]},
                              kGroupVolume | kGroupMute | kGroupSolo);
    off.active = false;
    CHECK_APPLY(r.h, off);
    const EditState& e = *r.h.current().edit;
    CHECK((linking_groups(e, r.t[2], kGroupMute) == std::vector<Id>{r.pair}));
    CHECK((group_peers(e, r.t[2], kGroupMute) == std::vector<Id>{r.t[3]}));
    CHECK(group_peers(e, r.t[0], kGroupMute).empty());
    // A group that does not carry the attribute does not link it either.
    CHECK(linking_groups(e, r.t[2], kGroupArm).empty());
    return 0;
}

// Every peer once, in session order, and the same output for the same input:
// two replicas expanding one move must build identical Compounds.
int test_once_ordered_deterministic() {
    Rig r;
    if (build(r) != 0) return 1;
    // A group listing members out of session order, overlapping both others.
    const Id back = r.h.current().next_id;
    CHECK_APPLY(r.h, make_group(back, {r.t[4], r.t[3], r.t[2], r.t[0]},
                                kGroupVolume | kGroupMute | kGroupSolo));
    const EditState& e = *r.h.current().edit;
    CHECK((linking_groups(e, r.t[2], kGroupVolume) == std::vector<Id>{r.drums, r.pair, back}));
    CHECK((group_peers(e, r.t[2], kGroupVolume) ==
           std::vector<Id>{r.t[0], r.t[1], r.t[3], r.t[4]}));
    TrackMix a = mix_of(r.h.current(), r.t[2]);
    a.gain_db -= 6.0f;
    a.mute = true;   // volume and mute reach the same peers; still one each
    const std::vector<TrackMix> out = group_follow(r.h.current(), a);
    CHECK(out.size() == 4);
    for (int i = 0, k = 0; i < kTracks; ++i) {
        if (i == 2) continue;
        CHECK(out[static_cast<std::size_t>(k++)].track == r.t[i]);
    }
    CHECK(group_follow(r.h.current(), a) == out);
    // Applied as one Compound of SetMix, every member moved once.
    Compound c;
    c.ops.push_back(SetMix{a});
    for (const TrackMix& m : out) c.ops.push_back(SetMix{m});
    CHECK_APPLY(r.h, c);
    CHECK(mix_of(r.h.current(), r.t[4]).gain_db == -6.0f);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    int run = 0;
    const auto t = [&](int (*f)()) {
        ++run;
        failed += f();
    };
    t(test_shared_member_accepted_rest_refused);
    t(test_delete_shared_track_one_step);
    t(test_relative_twice_adds_once);
    t(test_absolute_wins);
    t(test_mute_solo_union);
    t(test_one_hop);
    t(test_suspended_ignored);
    t(test_once_ordered_deterministic);
    if (failed != 0) {
        std::fprintf(stderr, "model_groups_overlap: %d of %d failed\n", failed, run);
        return 1;
    }
    std::printf("model_groups_overlap: %d passed\n", run);
    return 0;
}
