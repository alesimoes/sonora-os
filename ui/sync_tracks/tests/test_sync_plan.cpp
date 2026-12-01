// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks' Apply (ADR-0353 Decision 4) on a real model History: one
// Compound, one undo step that restores the session exactly and one redo;
// every part plays its audio moved by exactly its stretch's offset; a
// crossfade at every join; group members get identical edits; low
// confidence untouched; no fragment shorter than a beat; readable names;
// the limits refused by name; and 40 tracks x 300 regions planned, applied
// and undone, with the times printed (never asserted).
#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

#include "model_test.h"
#include "sonora/model/history.h"
#include "sonora/model/playlist_regions.h"
#include "sonora/ui_sync_tracks/sync_plan.h"
#include "sonora/ui_sync_tracks/sync_preview.h"

using namespace model_test;
using namespace sonora::ui_sync_tracks;
namespace analyze = sonora::analyze;

namespace {

constexpr Frames kRate = 48000;

struct Session {
    History h{new_session(settings())};
    std::vector<Id> tracks, playlists;
};

// `count` tracks, each with `regions` butting regions of `len` frames from
// frame `start`, all from one long source per track (handles both sides).
int make_session(Session& s, int count, int regions, Frames len, Frames start) {
    for (int t = 0; t < count; ++t) {
        Ids ids(s.h.current());
        const AddTrack at = add_track(ids, "T" + std::to_string(t + 1));
        CHECK_APPLY(s.h, at);
        const AddSource src = add_source(ids, start + Frames(regions + 2) * len + kRate * 4, 1, at.track);
        CHECK_APPLY(s.h, src);
        // In chunks: one compound holds at most kMaxCompoundMembers.
        for (int r0 = 0; r0 < regions; r0 += 200) {
            Compound c;
            for (int r = r0; r < regions && r < r0 + 200; ++r) {
                const Frames pos = start + Frames(r) * len;
                c.ops.push_back(PlaceRegion{at.playlist, region(ids(), src.source.id, pos, len, pos + kRate)});
            }
            CHECK_APPLY(s.h, c);
        }
        s.tracks.push_back(at.track);
        s.playlists.push_back(at.playlist);
    }
    return 0;
}

analyze::SyncUnit moving_unit(const std::string& name, std::vector<std::uint64_t> ids,
                              std::vector<std::int64_t> offsets, std::vector<Frames> joins) {
    analyze::SyncUnit u;
    u.name = name;
    u.track_ids = std::move(ids);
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
    return u;
}

analyze::SyncReport base_report() {
    analyze::SyncReport r;
    r.sample_rate = std::uint32_t(kRate);
    r.reference_mode = "auto";
    r.tempo_found = true;
    r.bpm = 120.0;  // one beat = 24,000 frames
    r.bpm_confidence = 0.9;
    r.session_bpm = 120.0;
    return r;
}

std::function<Id()> id_source(const History& h) {
    auto next = std::make_shared<Id>(h.current().next_id);
    return [next] { return (*next)++; };
}

const Playlist& active_playlist(const Snapshot& s, Id track) {
    for (const auto& t : s.edit->tracks)
        if (t->id == track)
            for (const auto& p : t->playlists)
                if (p->id == t->active_playlist) return *p;
    static Playlist none;
    return none;
}

// The audio a region plays at timeline frame p is source frame
// p - position + source_offset: after the sync it must be the original's
// plus minus the offset of the stretch that owns p.
std::int64_t slip(const Region& r) { return r.source_offset - r.position; }

int test_apply_undo_redo() {
    Session s;
    if (make_session(s, 4, 4, 4 * kRate, kRate)) return 1;  // regions [1 s, 17 s)
    const Snapshot before = s.h.current();
    auto rep = base_report();
    rep.units.push_back(moving_unit("Bass", {s.tracks[0]}, {240, -384}, {6 * kRate + 4800}));
    rep.units.push_back(moving_unit("Drums", {s.tracks[1], s.tracks[2]}, {-96, 144, -48},
                                    {5 * kRate + 2400, 11 * kRate + 2400}));
    analyze::SyncUnit loose;
    loose.name = "Vox";
    loose.track_ids = {s.tracks[3]};
    loose.reason = "low confidence (0.21): left alone";
    loose.confidence = 0.21;
    rep.units.push_back(loose);
    const std::uint64_t fp = playlists_fingerprint(before, applied_tracks(rep));
    SyncPlan plan;
    std::string why;
    CHECK(build_sync_plan(rep, before, fp, id_source(s.h), {}, plan, why));
    if (!why.empty()) std::fprintf(stderr, "plan: %s\n", why.c_str());
    CHECK(plan.compound.label == "Sync Tracks");
    CHECK(plan.compound.ops.size() == 3);
    CHECK_APPLY(s.h, plan.compound);
    const Snapshot after = s.h.current();

    const Playlist& bass = active_playlist(after, s.tracks[0]);
    CHECK(bass.regions.size() == 5);  // one region cut once at the join
    CHECK(bass.crossfades.size() == 1);
    for (const Region& r : bass.regions) {
        const Frames mid = r.position + r.length / 2;
        const std::int64_t off = mid < 6 * kRate + 4800 ? 240 : -384;
        const Region& orig = active_playlist(before, s.tracks[0]).regions[std::size_t((mid - off - kRate) / (4 * kRate))];
        CHECK(slip(r) == slip(orig) - off);
    }
    bool named = false;
    for (const Region& r : bass.regions) named = named || r.name.find(".2") != std::string::npos;
    CHECK(named);
    for (const Crossfade& x : bass.crossfades) {
        const Region* l = find(bass, x.left);
        CHECK(l && l->end() == 6 * kRate + 4800 && x.length > 0);
        CHECK(x.shape == sonora::model::FadeShape::SCurve);  // the report's s_curve plays as the engine's S-curve
    }
    // Group members: the same layout, region for region.
    const Playlist& d1 = active_playlist(after, s.tracks[1]);
    const Playlist& d2 = active_playlist(after, s.tracks[2]);
    CHECK(d1.regions.size() == d2.regions.size());
    for (std::size_t i = 0; i < d1.regions.size() && i < d2.regions.size(); ++i)
        CHECK(d1.regions[i].position == d2.regions[i].position && d1.regions[i].length == d2.regions[i].length);
    // The first join falls 50 ms into a region: that fragment keeps the
    // neighbour's shift, so only the second join cuts.
    CHECK(d1.crossfades.size() == 1 && d2.crossfades.size() == 1);
    // Left alone.
    CHECK(active_playlist(after, s.tracks[3]) == active_playlist(before, s.tracks[3]));
    CHECK(invariants_hold(after));

    CHECK(s.h.undo_label() == "Sync Tracks");
    CHECK(s.h.undo());
    CHECK(*s.h.current().edit == *before.edit);
    CHECK(s.h.redo());
    CHECK(*s.h.current().edit == *after.edit);
    // A second Apply on the edited session is refused as stale.
    SyncPlan again;
    CHECK(!build_sync_plan(rep, s.h.current(), fp, id_source(s.h), {}, again, why));
    CHECK(why.find("edited after the analysis") != std::string::npos);

    const auto rows = preview_rows(rep, &plan, [](std::uint64_t id) { return "track " + std::to_string(id); });
    CHECK(rows.size() == 4);
    CHECK(rows[0].cuts == 1 && rows[0].piece_ms.size() == 2 && rows[0].moves);
    CHECK(!rows[3].moves && rows[3].status.find("Left alone") == 0);
    const auto sum = preview_summary(rep, rows);
    CHECK(sum.totals.find("3 tracks move") == 0);
    return 0;
}

int test_no_fragment_shorter_than_a_beat() {
    Session s;
    if (make_session(s, 1, 2, 4 * kRate, kRate)) return 1;  // a boundary at 5 s
    auto rep = base_report();
    // A join 50 ms after the region boundary: the first region's tail past
    // it would be a 50 ms part; it keeps the earlier offset instead.
    rep.units.push_back(moving_unit("Gtr", {s.tracks[0]}, {100, -100}, {5 * kRate + 2400}));
    SyncPlan plan;
    std::string why;
    CHECK(build_sync_plan(rep, s.h.current(), 0, id_source(s.h), {}, plan, why));
    CHECK_APPLY(s.h, plan.compound);
    for (const Region& r : active_playlist(s.h.current(), s.tracks[0]).regions) CHECK(r.length >= kRate / 2);
    CHECK(invariants_hold(s.h.current()));
    return 0;
}

int test_limits_refused_by_name() {
    Session s;
    if (make_session(s, 2, 3, 4 * kRate, kRate)) return 1;
    auto rep = base_report();
    rep.units.push_back(moving_unit("A", {s.tracks[0]}, {50, -50}, {4 * kRate}));
    rep.units.push_back(moving_unit("B", {s.tracks[1]}, {30}, {}));
    SyncPlan plan;
    std::string why;
    SyncPlanLimits few_regions;
    few_regions.max_regions = 3;
    CHECK(!build_sync_plan(rep, s.h.current(), 0, id_source(s.h), few_regions, plan, why));
    CHECK(why.find("T1 would hold 4 regions") != std::string::npos);
    SyncPlanLimits one_member;
    one_member.max_members = 1;
    CHECK(!build_sync_plan(rep, s.h.current(), 0, id_source(s.h), one_member, plan, why));
    CHECK(why.find("would edit 2 tracks") != std::string::npos);
    SyncPlanLimits tiny_wire;
    tiny_wire.max_encoded_bytes = 1024;
    CHECK(!build_sync_plan(rep, s.h.current(), 0, id_source(s.h), tiny_wire, plan, why));
    CHECK(why.find("one message may carry") != std::string::npos);
    return 0;
}

int test_forty_tracks_three_hundred_regions() {
    using clock = std::chrono::steady_clock;
    Session s;
    if (make_session(s, 40, 300, kRate, kRate)) return 1;  // 300 one-second regions per track
    auto rep = base_report();
    for (int t = 0; t < 40; ++t) {
        std::vector<std::int64_t> offs;
        std::vector<Frames> joins;
        // A wandering take: a new offset every 2 s, 150 stretches per track.
        for (int k = 0; k < 150; ++k) {
            offs.push_back(k % 2 ? 96 : -144);
            if (k > 0) joins.push_back(kRate + Frames(k) * 2 * kRate + kRate / 2);
        }
        rep.units.push_back(moving_unit("T" + std::to_string(t + 1), {s.tracks[std::size_t(t)]}, offs, joins));
    }
    SyncPlan plan;
    std::string why;
    const auto t0 = clock::now();
    CHECK(build_sync_plan(rep, s.h.current(), 0, id_source(s.h), {}, plan, why));
    const auto t1 = clock::now();
    CHECK_APPLY(s.h, plan.compound);
    const auto t2 = clock::now();
    CHECK(s.h.undo());
    const auto t3 = clock::now();
    CHECK(s.h.redo());
    const auto t4 = clock::now();
    std::size_t regions = 0, cuts = 0;
    for (const auto& t : plan.tracks) regions += t.regions_after, cuts += t.cuts;
    auto us = [](clock::duration d) { return (long long)std::chrono::duration_cast<std::chrono::microseconds>(d).count(); };
    std::printf("40 tracks x 300 regions: %zu regions after, %zu cuts, %zu members, %zu KiB encoded\n", regions, cuts,
                plan.compound.ops.size(), plan.encoded_bytes / 1024);
    std::printf("  plan %lld us, apply %lld us, undo %lld us, redo %lld us\n", us(t1 - t0), us(t2 - t1), us(t3 - t2),
                us(t4 - t3));
    CHECK(plan.compound.ops.size() == 40);
    CHECK(cuts == 40u * 149u);
    CHECK(invariants_hold(s.h.current()));
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_apply_undo_redo();
    failed += test_no_fragment_shorter_than_a_beat();
    failed += test_limits_refused_by_name();
    failed += test_forty_tracks_three_hundred_regions();
    if (failed) std::fprintf(stderr, "%d test(s) failed\n", failed);
    return failed ? 1 : 0;
}
