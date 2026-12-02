// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks' planner on region geometry (validation S30 to S34, design
// section 8): one shift across an operator's crossfade, a trim with a
// fade-out where two moved regions would overlap, the clamp at frame 0,
// nothing heard from outside a region's own source span, and fades, clip
// gain and the gain line carried by each part. Every plan is applied
// through the operation's own validation (I5).
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "model_test.h"
#include "sonora/model/history.h"
#include "sonora/ui_sync_tracks/sync_plan.h"

using namespace model_test;
using namespace sonora::ui_sync_tracks;
namespace analyze = sonora::analyze;

namespace {

constexpr Frames kRate = 48000;

struct One {
    History h{new_session(settings())};
    Id track = 0, playlist = 0, source = 0;
};

int make_track(One& o, Frames source_len) {
    Ids ids(o.h.current());
    const AddTrack t = add_track(ids, "Bass");
    CHECK_APPLY(o.h, t);
    const AddSource src = add_source(ids, source_len, 1, t.track);
    CHECK_APPLY(o.h, src);
    o.track = t.track;
    o.playlist = t.playlist;
    o.source = src.source.id;
    return 0;
}

analyze::SyncReport report(Id track, std::vector<std::int64_t> offs, std::vector<Frames> joins, Frames xf) {
    analyze::SyncReport r;
    r.sample_rate = std::uint32_t(kRate);
    r.reference_mode = "auto";
    r.tempo_found = true;
    r.bpm = 120.0;  // L_min = 0.375 s
    r.session_bpm = 120.0;
    analyze::SyncUnit u;
    u.name = "Bass";
    u.track_ids = {track};
    u.applied = true;
    u.confidence = 0.9;
    for (std::size_t i = 0; i < offs.size(); ++i) {
        analyze::SyncSegment seg;
        seg.offset = offs[i];
        seg.start = i == 0 ? 0 : joins[i - 1] - offs[i];
        u.segments.push_back(seg);
        if (i > 0) {
            analyze::SyncJoin j;
            j.at = joins[i - 1];
            j.left_offset = offs[i - 1];
            j.right_offset = offs[i];
            j.crossfade = xf;
            u.joins.push_back(j);
        }
    }
    r.units.push_back(u);
    return r;
}

std::function<Id()> ids_from(const History& h) {
    auto next = std::make_shared<Id>(h.current().next_id);
    return [next] { return (*next)++; };
}

const Playlist& pl(const History& h, Id track) {
    for (const auto& t : h.current().edit->tracks)
        if (t->id == track)
            for (const auto& p : t->playlists)
                if (p->id == t->active_playlist) return *p;
    static Playlist none;
    return none;
}

int plan_and_apply(One& o, const analyze::SyncReport& r, SyncPlan& plan) {
    std::string why;
    if (!build_sync_plan(r, o.h.current(), 0, ids_from(o.h), {}, plan, why)) {
        std::fprintf(stderr, "plan refused: %s\n", why.c_str());
        return 1;
    }
    CHECK_APPLY(o.h, plan.compound);
    CHECK(invariants_hold(o.h.current()));
    return 0;
}

// The parent each part came from: the original region whose source span
// holds it. Every part and every crossfade's handles inside that span (I5).
int check_inside_parents(const Playlist& before, const Playlist& after) {
    auto parent_of = [&](const Region& r) -> const Region* {
        for (const Region& p : before.regions)
            if (r.source_offset >= p.source_offset && r.source_offset + r.length <= p.source_offset + p.length)
                return &p;
        return nullptr;
    };
    for (const Region& r : after.regions) CHECK(parent_of(r) != nullptr);
    for (const Crossfade& x : after.crossfades) {
        // The operator's own crossfade, kept as it was, drew on handles
        // when it was made; only the joins Sync Tracks made are checked.
        bool operators = false;
        for (const Crossfade& old : before.crossfades) operators = operators || old == x;
        if (operators) continue;
        const Region* l = find(after, x.left);
        const Region* r = find(after, x.right);
        CHECK(l && r);
        Frames pre = 0, post = 0;
        crossfade_extent(x, pre, post);
        const Region* pl_ = parent_of(*l);
        const Region* pr = parent_of(*r);
        CHECK(pl_ && pr);
        CHECK(l->source_offset + l->length + post <= pl_->source_offset + pl_->length);
        CHECK(r->source_offset - pre >= pr->source_offset);
    }
    return 0;
}

int test_s30_one_shift_across_an_operator_crossfade() {
    One o;
    if (make_track(o, 20 * kRate)) return 1;
    Ids ids(o.h.current());
    const Id a = ids(), b = ids();
    Compound c;
    c.ops.push_back(PlaceRegion{o.playlist, region(a, o.source, kRate, 4 * kRate, 2 * kRate)});
    c.ops.push_back(PlaceRegion{o.playlist, region(b, o.source, 5 * kRate, 4 * kRate, 6 * kRate)});
    Crossfade x;
    x.left = a;
    x.right = b;
    x.length = 960;
    c.ops.push_back(SetCrossfade{o.playlist, x});
    CHECK_APPLY(o.h, c);
    const Playlist before = pl(o.h, o.track);
    // The change of shift is wanted right at the boundary.
    SyncPlan plan;
    if (plan_and_apply(o, report(o.track, {100, -200, 50}, {5 * kRate + 2400, 7 * kRate}, 960), plan)) return 1;
    const Playlist& after = pl(o.h, o.track);
    const Region* na = find(after, a);
    const Region* nb = find(after, b);
    CHECK(na && nb && na->end() == nb->position);
    CHECK(na->source_offset - na->position == nb->source_offset - nb->position);  // one shift
    CHECK(na->position == kRate + 100);
    bool kept = false;
    for (const Crossfade& k : after.crossfades) kept = kept || (k.left == a && k.right == b && k.length == 960);
    CHECK(kept);
    return check_inside_parents(before, after);
}

int test_s31_overlap_trimmed_with_a_fade_out() {
    One o;
    if (make_track(o, 20 * kRate)) return 1;
    Ids ids(o.h.current());
    const Id a = ids(), b = ids();
    Compound c;
    c.ops.push_back(PlaceRegion{o.playlist, region(a, o.source, kRate, 2 * kRate, 2 * kRate)});
    c.ops.push_back(PlaceRegion{o.playlist, region(b, o.source, 3 * kRate + 480, 2 * kRate, 6 * kRate)});
    CHECK_APPLY(o.h, c);
    const Frames d1 = 960, d2 = -240;  // +20 ms, -5 ms
    SyncPlan plan;
    if (plan_and_apply(o, report(o.track, {d1, d2}, {3 * kRate + 480 + d2}, 480), plan)) return 1;
    const Playlist& after = pl(o.h, o.track);
    const Region* na = find(after, a);
    const Region* nb = find(after, b);
    CHECK(na && nb);
    CHECK(na->end() <= nb->position);
    CHECK(na->fade_out.length >= 240);
    CHECK(nb->position == 3 * kRate + 480 + d2 && nb->source_offset == 6 * kRate);  // its first frame intact
    return 0;
}

int test_s32_clamped_at_the_session_start() {
    One o;
    if (make_track(o, 10 * kRate)) return 1;
    Ids ids(o.h.current());
    const Id a = ids();
    CHECK_APPLY(o.h, (PlaceRegion{o.playlist, region(a, o.source, 100, 2 * kRate, kRate)}));
    SyncPlan plan;
    if (plan_and_apply(o, report(o.track, {-500}, {}, 0), plan)) return 1;
    const Region* na = find(pl(o.h, o.track), a);
    // The offset is kept and the head trimmed: the source frame that was at
    // 100 + 500 is at 100 - 500 + 500 after the move, on the planned beat.
    CHECK(na && na->position == 0 && na->source_offset == kRate + 400 && na->length == 2 * kRate - 400);
    CHECK(!plan.tracks.empty() && plan.tracks[0].clamped);
    bool said = false;
    for (const auto& n : plan.notes) said = said || n.find("session start") != std::string::npos;
    CHECK(said);
    return 0;
}

// A drum track as "Align drums" leaves it: three abutting regions, a join
// every half second with shifts of either sign up to 30 ms, the first one
// early enough to try to go before frame 0. The applied playlist has no
// region over another, none before frame 0, and every join it made is a
// crossfade before the cut (owner, lvl2: the "encavaladinhas").
int test_kit_apply_has_no_overlaps() {
    One o;
    if (make_track(o, 20 * kRate)) return 1;
    Ids ids(o.h.current());
    const Frames span = 4 * kRate;
    for (int i = 0; i < 3; ++i)
        CHECK_APPLY(o.h, (PlaceRegion{o.playlist, region(ids(), o.source, 200 + i * span, span, kRate + i * span)}));
    std::vector<std::int64_t> offs;
    std::vector<Frames> joins;
    const std::int64_t pattern[] = {-1440, 960, -480, 1440, -960, 0, 720, -1200};
    for (int k = 0; k < 24; ++k) {
        offs.push_back(pattern[k % 8]);
        if (k > 0) joins.push_back(200 + Frames(k) * kRate / 2);
    }
    SyncPlan plan;
    if (plan_and_apply(o, report(o.track, offs, joins, 480), plan)) return 1;
    const Playlist& after = pl(o.h, o.track);
    CHECK(after.regions.size() > 3);
    std::size_t overlaps = 0;
    for (std::size_t i = 0; i < after.regions.size(); ++i) {
        if (after.regions[i].position < 0) ++overlaps;
        if (i + 1 < after.regions.size() && after.regions[i].end() > after.regions[i + 1].position) ++overlaps;
    }
    CHECK(overlaps == 0);
    for (const Crossfade& x : after.crossfades) CHECK(x.align == Align::Pre && x.length >= 240);
    return 0;
}

// Pieces of one region pushed forward must not leave silence between them:
// the source between two pieces is played by the earlier one (measured on the
// owner's session: 50-90 ms of real signal lost per join).
int test_pushed_forward_parts_leave_no_gap() {
    One o;
    if (make_track(o, 20 * kRate)) return 1;
    Ids ids(o.h.current());
    const Frames span = 12 * kRate;
    CHECK_APPLY(o.h, (PlaceRegion{o.playlist, region(ids(), o.source, 200, span, kRate)}));
    std::vector<std::int64_t> offs;
    std::vector<Frames> joins;
    const std::int64_t pattern[] = {0, 960, 1440, 480, 1920, 720, 2400, 0};
    for (int k = 0; k < 16; ++k) {
        offs.push_back(pattern[k % 8]);
        if (k > 0) joins.push_back(200 + Frames(k) * kRate * 3 / 4);
    }
    SyncPlan plan;
    if (plan_and_apply(o, report(o.track, offs, joins, 480), plan)) return 1;
    const Playlist& after = pl(o.h, o.track);
    CHECK(after.regions.size() > 3);
    std::size_t gaps = 0;
    for (std::size_t i = 0; i + 1 < after.regions.size(); ++i)
        if (after.regions[i].end() < after.regions[i + 1].position) ++gaps;
    CHECK(gaps == 0);
    return 0;
}

int test_s33_nothing_from_outside_the_span() {
    One o;
    if (make_track(o, 10 * kRate)) return 1;
    Ids ids(o.h.current());
    const Id a = ids();
    // Trimmed tightly: a click 5 ms past its end in the source must stay
    // unheard, however long a crossfade the report asks for.
    CHECK_APPLY(o.h, (PlaceRegion{o.playlist, region(a, o.source, kRate, kRate, 3 * kRate)}));
    const Playlist before = pl(o.h, o.track);
    SyncPlan plan;
    if (plan_and_apply(o, report(o.track, {300, -300}, {kRate + kRate / 2}, 4 * kRate), plan)) return 1;
    const Playlist& after = pl(o.h, o.track);
    CHECK(after.regions.size() == 2);
    CHECK(after.crossfades.size() == 1);
    return check_inside_parents(before, after);
}

int test_s34_fades_and_gain_carried_by_each_part() {
    One o;
    if (make_track(o, 10 * kRate)) return 1;
    Ids ids(o.h.current());
    const Id a = ids();
    Region r = region(a, o.source, kRate, 3 * kRate, 2 * kRate);
    r.fade_in.length = 480;
    r.fade_out.length = 960;
    r.gain_db = -3.0f;
    r.gain_line = {{2 * kRate + 1000, -6.0f}, {4 * kRate, 2.0f}};
    CHECK_APPLY(o.h, (PlaceRegion{o.playlist, r}));
    SyncPlan plan;
    if (plan_and_apply(o, report(o.track, {120, -120}, {2 * kRate + kRate / 2}, 960), plan)) return 1;
    const Playlist& after = pl(o.h, o.track);
    CHECK(after.regions.size() == 2);
    if (after.regions.size() != 2) return 1;
    const Region& p1 = after.regions[0];
    const Region& p2 = after.regions[1];
    CHECK(p1.fade_in.length == 480 && p1.fade_out.length == 0);
    CHECK(p2.fade_in.length == 0 && p2.fade_out.length == 960);
    // The gain line is in source frames, so each part plays exactly the
    // original's gain at every source frame it plays.
    CHECK(p1.gain_db == -3.0f && p2.gain_db == -3.0f);
    CHECK(p1.gain_line == r.gain_line && p2.gain_line == r.gain_line);
    CHECK(p2.name == r.name + ".2");
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_s30_one_shift_across_an_operator_crossfade();
    failed += test_s31_overlap_trimmed_with_a_fade_out();
    failed += test_s32_clamped_at_the_session_start();
    failed += test_kit_apply_has_no_overlaps();
    failed += test_pushed_forward_parts_leave_no_gap();
    failed += test_s33_nothing_from_outside_the_span();
    failed += test_s34_fades_and_gain_carried_by_each_part();
    if (failed) std::fprintf(stderr, "%d test(s) failed\n", failed);
    return failed ? 1 : 0;
}
