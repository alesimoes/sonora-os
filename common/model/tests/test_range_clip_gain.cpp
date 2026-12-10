// SPDX-License-Identifier: GPL-3.0-or-later
// Range clip gain (ADR-0363 section 5): only what the range covers changes,
// a whole region on its gain, a cut one on its line, one Compound, one undo.
#include "range_rig.h"
#include "sonora/model/range_clip_gain.h"

namespace {

using namespace sonora::model;
using namespace model_test;
using range_rig::Rig;

RangeGainRequest request(const Rig& r, Frames from, Frames to, float db, Frames ramp) {
    RangeGainRequest q;
    q.tracks = r.tracks;
    q.from = from;
    q.to = to;
    q.db = db;
    q.ramp = ramp;
    return q;
}

bool has_point(const std::vector<GainPoint>& line, Frames at, float db) {
    for (const GainPoint& p : line) {
        if (p.at == at && p.db > db - 1e-4f && p.db < db + 1e-4f) return true;
    }
    std::fprintf(stderr, "  no point %lld at %.2f dB\n", static_cast<long long>(at), double(db));
    return false;
}

int whole_regions_take_gain_and_cut_ones_a_line_inside_only() {
    Rig r(2);
    const Id cut = r.place(0, 0, 10000);
    const Id whole = r.place(1, 4500, 1000);
    CHECK(cut != 0 && whole != 0);
    const std::string before = r.bytes();
    const RangeGainPlan plan = plan_range_clip_gain(r.h.current(), request(r, 4000, 6000, -6.0f, 100));
    CHECK(plan.refusal.empty());
    CHECK(plan.compound.ops.size() == 2);
    CHECK_APPLY(r.h, Operation(plan.compound));
    CHECK(invariants_hold(r.h.current()));

    const Region* c = find(r.playlist(0), cut);
    CHECK(c != nullptr && c->gain_db == 0.0f);
    CHECK(c->gain_line.size() == 4);
    CHECK(has_point(c->gain_line, 4000, 0.0f));
    CHECK(has_point(c->gain_line, 4100, -6.0f));
    CHECK(has_point(c->gain_line, 5900, -6.0f));
    CHECK(has_point(c->gain_line, 6000, 0.0f));

    const Region* w = find(r.playlist(1), whole);
    CHECK(w != nullptr && w->gain_db == -6.0f && w->gain_line.empty());

    CHECK(r.h.undo());
    CHECK(r.bytes() == before);
    return 0;
}

int absolute_sets_the_level_and_a_zero_ramp_steps() {
    Rig r(1);
    const Id a = r.place(0, 0, 1000);
    const Id b = r.place(0, 2000, 4000);
    CHECK(a != 0 && b != 0);
    std::string e;
    CHECK(r.h.apply(SetRegionGain{r.playlist(0).id, a, -2.0f, {}}, e));
    RangeGainRequest q = request(r, 0, 3000, 3.0f, 0);
    q.absolute = true;
    const RangeGainPlan plan = plan_range_clip_gain(r.h.current(), q);
    CHECK(plan.refusal.empty());
    CHECK_APPLY(r.h, Operation(plan.compound));
    CHECK(find(r.playlist(0), a)->gain_db == 3.0f);
    // b plays from source frame 2000 at timeline 2000; the range ends at
    // 3000, so its line steps back from +3 dB to 0 dB there.
    const Region* cb = find(r.playlist(0), b);
    CHECK(cb->gain_db == 0.0f);
    CHECK(has_point(cb->gain_line, 2999, 3.0f));
    CHECK(has_point(cb->gain_line, 3000, 0.0f));
    return 0;
}

int keeps_an_existing_line_outside_the_range() {
    Rig r(1);
    const Id id = r.place(0, 0, 10000);
    std::string e;
    CHECK(r.h.apply(SetRegionGain{r.playlist(0).id, id, 0.0f, {{1000, -3.0f}, {9000, -3.0f}}}, e));
    const RangeGainPlan plan = plan_range_clip_gain(r.h.current(), request(r, 4000, 6000, -6.0f, 0));
    CHECK_APPLY(r.h, Operation(plan.compound));
    const Region* c = find(r.playlist(0), id);
    CHECK(has_point(c->gain_line, 1000, -3.0f));
    CHECK(has_point(c->gain_line, 3999, -3.0f));
    CHECK(has_point(c->gain_line, 4000, -9.0f));
    CHECK(has_point(c->gain_line, 5999, -9.0f));
    CHECK(has_point(c->gain_line, 6000, -3.0f));
    CHECK(has_point(c->gain_line, 9000, -3.0f));
    return 0;
}

int clamps_at_the_limit_and_counts_it() {
    Rig r(1);
    const Id id = r.place(0, 1000, 1000);
    std::string e;
    CHECK(r.h.apply(SetRegionGain{r.playlist(0).id, id, -140.0f, {}}, e));
    const RangeGainPlan plan = plan_range_clip_gain(r.h.current(), request(r, 0, 5000, -10.0f, 0));
    CHECK(plan.refusal.empty() && plan.clamped == 1);
    CHECK_APPLY(r.h, Operation(plan.compound));
    CHECK(find(r.playlist(0), id)->gain_db == kMinGainDb);
    return 0;
}

int refuses_a_line_past_the_point_limit() {
    Rig r(1);
    const Id id = r.place(0, 0, 10000);
    std::vector<GainPoint> line;
    for (std::size_t i = 0; i < kMaxGainPoints; ++i) line.push_back({Frames(i) * 10, 0.0f});
    std::string e;
    CHECK(r.h.apply(SetRegionGain{r.playlist(0).id, id, 0.0f, line}, e));
    const RangeGainPlan plan = plan_range_clip_gain(r.h.current(), request(r, 4000, 6000, -3.0f, 0));
    CHECK(mentions(plan.refusal, "points") && plan.compound.ops.empty());
    return 0;
}

int refuses_whole() {
    Rig r(1);
    CHECK(r.place(0, 0, 1000) != 0);
    RangeGainPlan plan = plan_range_clip_gain(r.h.current(), request(r, 500, 500, -3.0f, 0));
    CHECK(!plan.refusal.empty() && plan.compound.ops.empty());
    plan = plan_range_clip_gain(r.h.current(), request(r, 0, 500, -3.0f, -1));
    CHECK(!plan.refusal.empty());
    RangeGainRequest q = request(r, 0, 500, -3.0f, 0);
    q.tracks.push_back(99999);
    plan = plan_range_clip_gain(r.h.current(), q);
    CHECK(!plan.refusal.empty() && plan.compound.ops.empty());
    q = request(r, 0, 500, -3.0f, 0);
    q.tracks.push_back(r.add_midi());
    plan = plan_range_clip_gain(r.h.current(), q);
    CHECK(mentions(plan.refusal, "MIDI") && plan.compound.ops.empty());
    return 0;
}

}  // namespace

int main() {
    if (whole_regions_take_gain_and_cut_ones_a_line_inside_only() != 0) return 1;
    if (absolute_sets_the_level_and_a_zero_ramp_steps() != 0) return 1;
    if (keeps_an_existing_line_outside_the_range() != 0) return 1;
    if (clamps_at_the_limit_and_counts_it() != 0) return 1;
    if (refuses_a_line_past_the_point_limit() != 0) return 1;
    if (refuses_whole() != 0) return 1;
    std::printf("test_range_clip_gain: ok\n");
    return 0;
}
