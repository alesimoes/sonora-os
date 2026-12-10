// SPDX-License-Identifier: GPL-3.0-or-later
// Range nudge and drag (ADR-0363 section 4): the parts inside the range move
// together on every track, cut at the edges, one Compound, one undo.
#include "range_rig.h"
#include "sonora/model/range_shift.h"

namespace {

using namespace sonora::model;
using namespace model_test;
using range_rig::Rig;

RangeShiftRequest request(const Rig& r, Frames from, Frames to, Frames delta) {
    RangeShiftRequest q;
    q.tracks = r.tracks;
    q.from = from;
    q.to = to;
    q.delta = delta;
    return q;
}

const Region* starting_at(const Playlist& p, Frames position) {
    for (const Region& x : p.regions) {
        if (x.position == position) return &x;
    }
    return nullptr;
}

int moves_inside_parts_on_every_track_and_keeps_them_aligned() {
    Rig r(2);
    CHECK(r.place(0, 0, 10000) != 0);
    CHECK(r.place(1, 2000, 4000) != 0);
    const std::string before = r.bytes();
    const RangeShiftPlan plan =
        plan_range_shift(r.h.current(), request(r, 4000, 8000, 1000), r.h.current().next_id);
    CHECK(plan.refusal.empty());
    CHECK(plan.moved == 2);
    CHECK(plan.compound.ops.size() == 5);   // three splits, two moves
    CHECK_APPLY(r.h, Operation(plan.compound));
    CHECK(invariants_hold(r.h.current()));

    // Track 0: the left part stays, the inside part plays the same audio
    // 1000 frames later, and what it lands on is overwritten.
    const Playlist& a = r.playlist(0);
    const Region* left = starting_at(a, 0);
    const Region* moved = starting_at(a, 5000);
    const Region* right = starting_at(a, 9000);
    CHECK(left != nullptr && left->length == 4000);
    CHECK(moved != nullptr && moved->length == 4000 && moved->source_offset == 4000);
    CHECK(right != nullptr && right->length == 1000 && right->source_offset == 9000);
    CHECK(a.regions.size() == 3);

    // Track 1: the region the range starts in is cut there, its inside part
    // moves by the same delta, so both tracks stay in step.
    const Playlist& b = r.playlist(1);
    const Region* kept = starting_at(b, 2000);
    const Region* shifted = starting_at(b, 5000);
    CHECK(kept != nullptr && kept->length == 2000);
    CHECK(shifted != nullptr && shifted->length == 2000 && shifted->source_offset == 4000);

    CHECK(r.h.undo());
    CHECK(r.bytes() == before);
    return 0;
}

int moves_back_and_reserves_ids_in_order() {
    Rig r(1);
    CHECK(r.place(0, 1000, 1000) != 0);
    CHECK(r.place(0, 3000, 1000) != 0);
    const Id next = r.h.current().next_id;
    const RangeShiftPlan plan = plan_range_shift(r.h.current(), request(r, 0, 5000, -500), next);
    CHECK(plan.refusal.empty());
    CHECK(plan.compound.ops.size() == 2);
    const MoveRegion* first = get_if<MoveRegion>(&plan.compound.ops[0]);
    const MoveRegion* second = get_if<MoveRegion>(&plan.compound.ops[1]);
    CHECK(first != nullptr && second != nullptr);
    CHECK(first->position == 500 && second->position == 2500);   // earliest first going back
    CHECK(first->split_right_id == next && second->split_right_id == next + 1);
    CHECK(plan.next_id == next + 2);
    CHECK_APPLY(r.h, Operation(plan.compound));
    CHECK(starting_at(r.playlist(0), 500) != nullptr);
    CHECK(starting_at(r.playlist(0), 2500) != nullptr);
    return 0;
}

// Going later, the rightmost part moves first: moved the other way round,
// the left part would land on the right one before it left and cut it.
int a_part_moving_onto_the_next_one_does_not_cut_it() {
    Rig r(1);
    const Id a = r.place(0, 1000, 1000);
    const Id b = r.place(0, 2500, 1000);
    CHECK(a != 0 && b != 0);
    const RangeShiftPlan plan =
        plan_range_shift(r.h.current(), request(r, 0, 5000, 1000), r.h.current().next_id);
    CHECK(plan.refusal.empty());
    CHECK_APPLY(r.h, Operation(plan.compound));
    const Region* ma = find(r.playlist(0), a);
    const Region* mb = find(r.playlist(0), b);
    CHECK(ma != nullptr && ma->position == 2000 && ma->length == 1000);
    CHECK(mb != nullptr && mb->position == 3500 && mb->length == 1000);
    CHECK(r.playlist(0).regions.size() == 2);
    return 0;
}

int refuses_whole() {
    Rig r(2);
    CHECK(r.place(0, 100, 1000) != 0);
    const Id next = r.h.current().next_id;
    RangeShiftPlan plan = plan_range_shift(r.h.current(), request(r, 0, 2000, -200), next);
    CHECK(!plan.refusal.empty() && plan.compound.ops.empty());
    plan = plan_range_shift(r.h.current(), request(r, 2000, 1000, 10), next);
    CHECK(!plan.refusal.empty() && plan.compound.ops.empty());
    plan = plan_range_shift(r.h.current(), request(r, 0, 2000, 0), next);
    CHECK(!plan.refusal.empty());
    RangeShiftRequest q = request(r, 0, 2000, 10);
    q.tracks.push_back(99999);
    plan = plan_range_shift(r.h.current(), q, next);
    CHECK(!plan.refusal.empty() && plan.compound.ops.empty());
    q = request(r, 0, 2000, 10);
    q.tracks.push_back(r.add_midi());
    plan = plan_range_shift(r.h.current(), q, next);
    CHECK(mentions(plan.refusal, "MIDI") && plan.compound.ops.empty());
    return 0;
}

int an_empty_range_plans_nothing() {
    Rig r(1);
    CHECK(r.place(0, 5000, 1000) != 0);
    const RangeShiftPlan plan =
        plan_range_shift(r.h.current(), request(r, 0, 2000, 10), r.h.current().next_id);
    CHECK(plan.refusal.empty() && plan.compound.ops.empty() && plan.moved == 0);
    return 0;
}

}  // namespace

int main() {
    if (moves_inside_parts_on_every_track_and_keeps_them_aligned() != 0) return 1;
    if (moves_back_and_reserves_ids_in_order() != 0) return 1;
    if (a_part_moving_onto_the_next_one_does_not_cut_it() != 0) return 1;
    if (refuses_whole() != 0) return 1;
    if (an_empty_range_plans_nothing() != 0) return 1;
    std::printf("test_range_shift: ok\n");
    return 0;
}
