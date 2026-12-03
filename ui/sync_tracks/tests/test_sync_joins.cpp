// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks' Apply never leaves a bare butt join over a source jump
// (ADR-0353; measured on the owner's drums: ~57 bare joins per track after
// Apply, clicks up to -0.5 dBFS on the kicks). A join whose stretch numbers
// are not consecutive (a short middle part merged away) and a join at a
// piece cut at its own region's start both get a crossfade of at least
// 5 ms from the source's handles; with no handle, both sides fade; the
// operator's own butt join, moved as a whole, stays bare.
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
constexpr Frames kMinFade = kRate / 200;  // 5 ms, the planner's floor

struct Placed {
    Frames position, length, source_offset;
};

struct Session {
    History h{new_session(settings())};
    Id track = 0;
};

// One track whose regions all come from one 30 s source.
int make_session(Session& s, const std::vector<Placed>& regions) {
    Ids ids(s.h.current());
    const AddTrack at = add_track(ids, "Kick");
    CHECK_APPLY(s.h, at);
    const AddSource src = add_source(ids, 30 * kRate, 1, at.track);
    CHECK_APPLY(s.h, src);
    Compound c;
    for (const Placed& p : regions)
        c.ops.push_back(PlaceRegion{at.playlist, region(ids(), src.source.id, p.position, p.length, p.source_offset)});
    CHECK_APPLY(s.h, c);
    s.track = at.track;
    return 0;
}

analyze::SyncReport report(Id track, std::vector<std::int64_t> offsets, std::vector<Frames> joins) {
    analyze::SyncReport r;
    r.sample_rate = std::uint32_t(kRate);
    r.reference_mode = "auto";
    r.tempo_found = true;
    r.bpm = 120.0;  // min piece: three quarters of a beat, 18,000 frames
    r.bpm_confidence = 0.9;
    r.session_bpm = 120.0;
    analyze::SyncUnit u;
    u.name = "Drums";
    u.track_ids = {track};
    u.applied = true;
    u.confidence = 0.9;
    for (std::size_t i = 0; i < offsets.size(); ++i) {
        analyze::SyncSegment seg;
        seg.offset = offsets[i];
        seg.start = i == 0 ? 0 : joins[i - 1] - offsets[i];
        seg.confidence = 0.9;
        u.segments.push_back(seg);
        if (i > 0) {
            analyze::SyncJoin j;
            j.at = joins[i - 1];
            j.left_offset = offsets[i - 1];
            j.right_offset = offsets[i];
            j.crossfade = kRate / 50;  // 20 ms
            j.shape = analyze::SyncFade::s_curve;
            u.joins.push_back(j);
        }
    }
    r.units.push_back(u);
    return r;
}

int apply_sync(Session& s, const analyze::SyncReport& rep, SyncPlan& plan) {
    auto next = std::make_shared<Id>(s.h.current().next_id);
    std::string why;
    CHECK(build_sync_plan(rep, s.h.current(), 0, [next] { return (*next)++; }, {}, plan, why));
    CHECK_APPLY(s.h, plan.compound);
    CHECK(invariants_hold(s.h.current()));
    return 0;
}

const Crossfade* crossfade_at(const Playlist& p, const Region& a, const Region& b) {
    for (const Crossfade& x : p.crossfades)
        if (x.left == a.id && x.right == b.id) return &x;
    return nullptr;
}

bool continuous(const Region& a, const Region& b) {
    return a.channels == b.channels && b.source_offset == a.source_offset + a.length;
}

// Every butt join over a source jump is a crossfade of at least 5 ms, or
// both sides fade by at least that much.
int no_bare_discontinuous_join(const Playlist& p) {
    for (std::size_t i = 0; i + 1 < p.regions.size(); ++i) {
        const Region& a = p.regions[i];
        const Region& b = p.regions[i + 1];
        if (a.end() != b.position || continuous(a, b)) continue;
        const Crossfade* x = crossfade_at(p, a, b);
        const bool faded = a.fade_out.length >= kMinFade && b.fade_in.length >= kMinFade;
        if (!(x && x->length >= kMinFade) && !faded) {
            std::fprintf(stderr, "  bare join at %lld: source %lld -> %lld\n", (long long)b.position,
                         (long long)(a.source_offset + a.length), (long long)b.source_offset);
            return 1;
        }
    }
    return 0;
}

const Playlist& active_playlist(const Snapshot& s, Id track) {
    for (const auto& t : s.edit->tracks)
        if (t->id == track)
            for (const auto& p : t->playlists)
                if (p->id == t->active_playlist) return *p;
    static Playlist none;
    return none;
}

// Two joins 100 ms apart: the middle part is shorter than a beat and goes
// to the part before it, so the parts left are stretches 0 and 2.
int test_join_after_a_dropped_middle_part() {
    Session s;
    if (make_session(s, {{kRate, 16 * kRate, 2 * kRate}})) return 1;
    SyncPlan plan;
    if (apply_sync(s, report(s.track, {100, -100, 200}, {8 * kRate, 8 * kRate + 4800}), plan)) return 1;
    const Playlist& p = active_playlist(s.h.current(), s.track);
    CHECK(p.regions.size() == 2);
    CHECK(p.regions[0].end() == p.regions[1].position);
    CHECK(!continuous(p.regions[0], p.regions[1]));
    const Crossfade* x = crossfade_at(p, p.regions[0], p.regions[1]);
    CHECK(x && x->length >= kMinFade && x->align == Align::Pre);
    CHECK(no_bare_discontinuous_join(p) == 0);
    return 0;
}

// Two butting regions, the join on their boundary: the later part starts
// at its own region's start and plays 300 frames further into the source,
// a 600-frame jump across the join. The source has 6 s before it.
int test_join_at_a_region_start_uses_source_handles() {
    Session s;
    if (make_session(s, {{kRate, 4 * kRate, 2 * kRate}, {5 * kRate, 4 * kRate, 6 * kRate}})) return 1;
    SyncPlan plan;
    if (apply_sync(s, report(s.track, {300, -300}, {5 * kRate}), plan)) return 1;
    const Playlist& p = active_playlist(s.h.current(), s.track);
    CHECK(p.regions.size() == 2);
    CHECK(p.regions[0].end() == p.regions[1].position);
    CHECK(!continuous(p.regions[0], p.regions[1]));
    const Crossfade* x = crossfade_at(p, p.regions[0], p.regions[1]);
    CHECK(x && x->length >= kMinFade);
    CHECK(no_bare_discontinuous_join(p) == 0);
    return 0;
}

// The later region starts 100 frames into its source: no room for 5 ms
// before it, so both sides fade and the plan says so.
int test_no_handle_fades_both_sides() {
    Session s;
    if (make_session(s, {{kRate, 4 * kRate, 2 * kRate}, {5 * kRate, 4 * kRate, 0}})) return 1;
    SyncPlan plan;
    if (apply_sync(s, report(s.track, {100, -100}, {5 * kRate}), plan)) return 1;
    const Playlist& p = active_playlist(s.h.current(), s.track);
    CHECK(p.regions.size() == 2);
    CHECK(p.regions[0].end() == p.regions[1].position);
    CHECK(p.crossfades.empty());
    CHECK(p.regions[0].fade_out.length >= kMinFade && p.regions[1].fade_in.length >= kMinFade);
    CHECK(no_bare_discontinuous_join(p) == 0);
    bool noted = false;
    for (const std::string& n : plan.notes) noted = noted || n.find("faded out and in") != std::string::npos;
    CHECK(noted);
    return 0;
}

// The operator's butt join between two regions, moved as a whole by one
// offset, is theirs: no crossfade and no fade appears on it.
int test_operator_butt_join_left_as_it_was() {
    Session s;
    if (make_session(s, {{kRate, 4 * kRate, 2 * kRate}, {5 * kRate, 4 * kRate, 12 * kRate}})) return 1;
    SyncPlan plan;
    if (apply_sync(s, report(s.track, {300}, {}), plan)) return 1;
    const Playlist& p = active_playlist(s.h.current(), s.track);
    CHECK(p.regions.size() == 2);
    CHECK(p.regions[0].end() == p.regions[1].position);
    CHECK(p.crossfades.empty());
    CHECK(p.regions[0].fade_out.length == 0 && p.regions[1].fade_in.length == 0);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_join_after_a_dropped_middle_part();
    failed += test_join_at_a_region_start_uses_source_handles();
    failed += test_no_handle_fades_both_sides();
    failed += test_operator_butt_join_left_as_it_was();
    if (failed) std::fprintf(stderr, "%d test(s) failed\n", failed);
    return failed ? 1 : 0;
}
