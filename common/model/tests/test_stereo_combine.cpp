// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0279 sections 3 to 5: the real Combine / Split planner. Combine then
// undo gives back the exact session, split then combine gives back the same
// stereo track, each refusal cause changes nothing, pan becomes balance, the
// right side's dropped settings are listed, and a large session plans in a
// bounded number of members.

#include <string>
#include <vector>

#include "model_test.h"
#include "sonora/model/stereo_combine_planner.h"

using namespace sonora::model;
using namespace model_test;

namespace {

struct Pair {
    History h{new_session(settings())};
    Id top = 0, left = 0, bass = 0, right = 0;
    Id left_playlist = 0, right_playlist = 0;
    Id insert = 0, bus = 0;
};

bool has(const std::vector<std::string>& list, const std::string& what) {
    for (const std::string& s : list) {
        if (s == what) return true;
    }
    std::fprintf(stderr, "  expected \"%s\" among:", what.c_str());
    for (const std::string& s : list) std::fprintf(stderr, " [%s]", s.c_str());
    std::fprintf(stderr, "\n");
    return false;
}

std::size_t index_of(const Snapshot& s, Id track) {
    for (std::size_t i = 0; i < s.edit->tracks.size(); ++i) {
        if (s.edit->tracks[i]->id == track) return i;
    }
    return s.edit->tracks.size();
}

// "Top", "Keys L", "Bass", "Keys R": the pair is not adjacent. Two clips a
// side, R's 10 samples late with the same audio under them; an insert, a
// send and volume and pan lanes on L; R's fader at -3 dB.
int build(Pair& p, Frames r_shift = 10, std::size_t clips = 2) {
    Ids ids(p.h.current());
    for (const char* name : {"Top", "Keys L", "Bass", "Keys R"}) {
        const AddTrack t = add_track(ids, name);
        CHECK_APPLY(p.h, t);
        const std::string n = name;
        if (n == "Top") p.top = t.track;
        if (n == "Bass") p.bass = t.track;
        if (n == "Keys L") p.left = t.track, p.left_playlist = t.playlist;
        if (n == "Keys R") p.right = t.track, p.right_playlist = t.playlist;
    }
    const AddSource sl = add_source(ids, 2'000'000);
    const AddSource sr = add_source(ids, 2'000'000);
    CHECK_APPLY(p.h, sl);
    CHECK_APPLY(p.h, sr);
    for (std::size_t k = 0; k < clips; ++k) {
        const Frames at = 1000 + static_cast<Frames>(k) * 6000;
        CHECK_APPLY(p.h, (PlaceRegion{p.left_playlist, region(ids(), sl.source.id, at, 4800, at)}));
        CHECK_APPLY(p.h, (PlaceRegion{p.right_playlist,
                                      region(ids(), sr.source.id, at + r_shift, 4800, at + r_shift)}));
    }
    TrackMix lm = *p.h.current().mix.find(p.left);
    lm.pan = -1.0f;
    lm.gain_db = -1.0f;
    CHECK_APPLY(p.h, SetMix{lm});
    TrackMix rm = *p.h.current().mix.find(p.right);
    rm.pan = 1.0f;
    rm.gain_db = -3.0f;
    CHECK_APPLY(p.h, SetMix{rm});
    AddInsert ins;
    ins.track = p.left;
    ins.insert = p.insert = ids();
    ins.plugin = PluginRef{PluginFormat::Lv2, "urn:test:eq", "Test EQ", "1"};
    ins.params = {{"gain", 2.0f}};
    CHECK_APPLY(p.h, ins);
    AddBus bus;
    bus.bus = p.bus = ids();
    bus.name = "Verb";
    CHECK_APPLY(p.h, bus);
    AddSend send;
    send.strip = p.left;
    send.send = ids();
    send.bus = p.bus;
    send.mix.level_db = -6.0f;
    CHECK_APPLY(p.h, send);
    CHECK_APPLY(p.h, (EditAutomation{p.left, AutomationParam::Volume, 0, kMaxInteger,
                                     {{0, -2.0f}, {48000, -4.0f}}}));
    CHECK_APPLY(p.h, (EditAutomation{p.left, AutomationParam::Pan, 0, kMaxInteger, {{0, -1.0f}}}));
    return 0;
}

int combine_then_undo() {
    Pair p;
    CHECK(build(p) == 0);
    const Snapshot before = p.h.current();
    const ModelStereoPlanner planner;
    const StereoPlan plan = planner.plan_combine(before, p.left, p.right);
    CHECK(!plan.refused);
    CHECK(plan.compound.label == "Combine to Stereo");
    CHECK(has(plan.dropped, "R fader -3.0 dB"));
    CHECK(has(plan.dropped, "pan automation"));
    CHECK_APPLY(p.h, plan.compound);
    const Snapshot& after = p.h.current();
    CHECK(invariants_hold(after));
    CHECK(after.edit->tracks.size() == 3);
    const TrackEdit& t = *after.edit->tracks[1];
    CHECK(t.name == "Keys" && t.channels == 2);
    CHECK(after.edit->tracks[0]->id == p.top && after.edit->tracks[2]->id == p.bass);
    const Playlist& pl = playlist_of(after, 1);
    CHECK(pl.regions.size() == 2);
    for (const Region& r : pl.regions) {
        CHECK(r.channels.size() == 2 && r.channels[0].source != r.channels[1].source);
        CHECK(r.length == 4800);
    }
    CHECK(pl.regions[0].position == 1000);
    CHECK(t.inserts.size() == 1 && t.inserts[0].plugin.id == "urn:test:eq");
    const InsertMix* values = after.mix.find_insert(t.inserts[0].id);
    CHECK(values != nullptr && values->params.size() == 1 && values->params[0].value == 2.0f);
    CHECK(t.sends.size() == 1 && t.sends[0].bus == p.bus);
    CHECK(after.mix.find_send(t.sends[0].id)->level_db == -6.0f);
    CHECK(t.lane(AutomationParam::Volume) != nullptr);
    CHECK(t.lane(AutomationParam::Pan) == nullptr);
    const TrackMix* mix = after.mix.find(t.id);
    CHECK(mix != nullptr && mix->pan == 0.0f && mix->gain_db == -1.0f && mix->input.size() == 2);

    // One undo step brings both mono tracks back exactly.
    CHECK(p.h.undo());
    CHECK(*p.h.current().edit == *before.edit);
    CHECK(same_document(p.h.current(), before));
    CHECK(p.h.redo());
    CHECK(p.h.current().edit->tracks[1]->name == "Keys");
    return 0;
}

int split_then_combine() {
    Pair p;
    CHECK(build(p) == 0);
    const ModelStereoPlanner planner;
    CHECK_APPLY(p.h, planner.plan_combine(p.h.current(), p.left, p.right).compound);
    const Snapshot stereo = p.h.current();
    const Id keys = stereo.edit->tracks[1]->id;

    const StereoPlan split = planner.plan_split(stereo, keys);
    CHECK(!split.refused);
    CHECK_APPLY(p.h, split.compound);
    const Snapshot& mono = p.h.current();
    CHECK(invariants_hold(mono));
    CHECK(mono.edit->tracks.size() == 4);
    const TrackEdit& l = *mono.edit->tracks[1];
    const TrackEdit& r = *mono.edit->tracks[2];
    CHECK(l.name == "Keys L" && r.name == "Keys R" && l.channels == 1 && r.channels == 1);
    CHECK(mono.mix.find(l.id)->pan == -1.0f && mono.mix.find(r.id)->pan == 1.0f);
    CHECK(l.inserts.size() == 1 && r.inserts.size() == 1);
    CHECK(l.inserts[0].id != r.inserts[0].id);
    const Playlist& lp = playlist_of(mono, 1);
    const Playlist& rp = playlist_of(mono, 2);
    const Playlist& sp = playlist_of(stereo, 1);
    CHECK(lp.regions.size() == 2 && rp.regions.size() == 2);
    CHECK(lp.regions[0].channels[0] == sp.regions[0].channels[0]);
    CHECK(rp.regions[0].channels[0] == sp.regions[0].channels[1]);

    // And back: the same stereo track, under new ids.
    const StereoPlan again = planner.plan_combine(mono, l.id, r.id);
    CHECK(!again.refused);
    CHECK_APPLY(p.h, again.compound);
    const Snapshot& back = p.h.current();
    const TrackEdit& k = *back.edit->tracks[1];
    CHECK(k.name == "Keys" && k.channels == 2 && k.inserts.size() == 1 && k.sends.size() == 1);
    const Playlist& bp = playlist_of(back, 1);
    CHECK(bp.regions.size() == sp.regions.size());
    for (std::size_t i = 0; i < bp.regions.size(); ++i) {
        CHECK(bp.regions[i].channels == sp.regions[i].channels);
        CHECK(bp.regions[i].position == sp.regions[i].position);
        CHECK(bp.regions[i].length == sp.regions[i].length);
    }
    CHECK(back.mix.find(k.id)->pan == 0.0f);
    // Two undo steps return to the stereo track as it was.
    CHECK(p.h.undo() && p.h.undo());
    CHECK(*p.h.current().edit == *stereo.edit);
    return 0;
}

int refusals() {
    const ModelStereoPlanner planner;
    {
        Pair p;
        CHECK(build(p, 40) == 0);
        const StereoPlan plan = planner.plan_combine(p.h.current(), p.left, p.right);
        CHECK(plan.refused && plan.refusal.cause == StereoRefusalCause::UnpairedClip);
        CHECK(plan.compound.ops.empty());
        CHECK(mentions(plan.refusal.text, "within 32 samples"));
    }
    {
        Pair p;
        CHECK(build(p, 32) == 0);
        CHECK(!planner.plan_combine(p.h.current(), p.left, p.right).refused);
    }
    {
        Pair p;
        CHECK(build(p) == 0);
        Ids ids(p.h.current());
        const Id other = ids();
        AddPlaylist add;
        add.track = p.right;
        add.playlist = other;
        add.name = "Keys R.02";
        CHECK_APPLY(p.h, add);
        const AddSource src = add_source(ids, 10000);
        CHECK_APPLY(p.h, src);
        CHECK_APPLY(p.h, (PlaceRegion{other, region(ids(), src.source.id, 0, 100)}));
        const StereoPlan plan = planner.plan_combine(p.h.current(), p.left, p.right);
        CHECK(plan.refused && plan.refusal.cause == StereoRefusalCause::InactivePlaylist);
        CHECK(mentions(plan.refusal.text, "\"Keys R\""));
    }
    {
        Pair p;
        CHECK(build(p) == 0);
        const Snapshot& s = p.h.current();
        CHECK(planner.plan_combine(s, p.left, p.left).refusal.cause ==
              StereoRefusalCause::NotTwoMonoAudio);
        CHECK(planner.plan_combine(s, p.left, 99999).refused);
        CHECK(planner.plan_split(s, p.left).refusal.cause == StereoRefusalCause::NotStereoAudio);
        CHECK_APPLY(p.h, planner.plan_combine(s, p.left, p.right).compound);
        const Id keys = p.h.current().edit->tracks[1]->id;
        CHECK(planner.plan_combine(p.h.current(), keys, p.bass).refusal.cause ==
              StereoRefusalCause::NotTwoMonoAudio);
    }
    return 0;
}

int balance_and_sides() {
    Pair p;
    CHECK(build(p) == 0);
    TrackMix lm = *p.h.current().mix.find(p.left);
    lm.pan = -0.2f;
    CHECK_APPLY(p.h, SetMix{lm});
    TrackMix rm = *p.h.current().mix.find(p.right);
    rm.pan = 0.6f;
    CHECK_APPLY(p.h, SetMix{rm});
    const ModelStereoPlanner planner;
    const StereoPlan plan = planner.plan_combine(p.h.current(), p.left, p.right);
    CHECK(has(plan.dropped, "balance +0.20"));
    CHECK_APPLY(p.h, plan.compound);
    const TrackMix* mix = p.h.current().mix.find(p.h.current().edit->tracks[1]->id);
    CHECK(mix->pan > 0.19f && mix->pan < 0.21f);

    Pair q;
    CHECK(build(q) == 0);
    Id l = 0, r = 0;
    CHECK(order_stereo_sides(q.h.current(), q.right, q.left, l, r) && l == q.left && r == q.right);
    CHECK(order_stereo_sides(q.h.current(), q.bass, q.top, l, r) && l == q.top && r == q.bass);
    CHECK(!order_stereo_sides(q.h.current(), q.top, q.top, l, r));
    CHECK(find_stereo_partner(q.h.current(), q.right, l, r) && l == q.left && r == q.right);
    CHECK(!find_stereo_partner(q.h.current(), q.bass, l, r));
    return 0;
}

// The planner's cost is its members: one per clip plus a fixed handful,
// counted, never timed. Past one Compound's limit it refuses.
int large_session() {
    Pair p;
    CHECK(build(p, 0, 100) == 0);
    Ids ids(p.h.current());
    for (int i = 0; i < 96; ++i) CHECK_APPLY(p.h, add_track(ids, "T" + std::to_string(i)));
    const ModelStereoPlanner planner;
    const StereoPlan plan = planner.plan_combine(p.h.current(), p.left, p.right);
    CHECK(!plan.refused);
    // Remove R, AddTrack, Reorder, Colour, 100 clips, insert, send, volume
    // lane, remove L.
    CHECK(plan.compound.ops.size() == 4 + 100 + 3 + 1);
    CHECK_APPLY(p.h, plan.compound);
    CHECK(index_of(p.h.current(), p.top) == 0);

    Pair big;
    CHECK(build(big, 0, 260) == 0);
    const StereoPlan refused = planner.plan_combine(big.h.current(), big.left, big.right);
    CHECK(refused.refused && refused.compound.ops.empty());
    CHECK(mentions(refused.refusal.text, "at most 256"));
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += combine_then_undo();
    failed += split_then_combine();
    failed += refusals();
    failed += balance_and_sides();
    failed += large_session();
    if (failed == 0) std::printf("stereo_combine: all passed\n");
    return failed == 0 ? 0 : 1;
}
