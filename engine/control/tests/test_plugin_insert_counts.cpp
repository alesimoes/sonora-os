// SPDX-License-Identifier: GPL-3.0-or-later
//
// The hosts' touch counters reach the state block (ADR-0012 checklist 5,
// state layout 9). A fake PluginCounts stands in for the running hosts: each
// insert's unmapped touches land in its slot, each track's lost touches on
// the track, through the publisher a client reads; no hosting publishes 0;
// a session opened afresh (counts back to 0) is published as 0, not as the
// last session's figures.
#include <cstdio>
#include <filesystem>
#include <map>
#include <string>
#include <system_error>
#include <vector>

#include "sonora/api/state_block.h"
#include "sonora/api/state_view.h"
#include "sonora/model/history.h"
#include "sonora/model/operations.h"
#include "sonora/insert_latency.h"
#include "sonora/plugin_insert_counts.h"
#include "sonora/session.h"
#include "sonora/state_publisher.h"

using namespace sonora;
using namespace sonora::model;

static int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

namespace {

const std::string kDir = "test_plugin_insert_counts_session";

struct FakeCounts final : PluginCounts {
    std::map<Id, uint64_t> refused, unmapped, lost, latency;
    static uint64_t at(const std::map<Id, uint64_t>& m, Id id) {
        const auto it = m.find(id);
        return it == m.end() ? 0 : it->second;
    }
    uint64_t work_refused(Id insert) const override { return at(refused, insert); }
    uint64_t param_unmapped(Id insert) const override { return at(unmapped, insert); }
    uint64_t touches_lost(Id track) const override { return at(lost, track); }
    uint32_t insert_latency(Id insert) const override {
        return static_cast<uint32_t>(at(latency, insert));
    }
};

AddTrack track_op(Id track, Id playlist, const std::string& name) {
    AddTrack op;
    op.track = track;
    op.playlist = playlist;
    op.name = name;
    op.playlist_name = name + ".01";
    op.mix.input.push_back(0);
    return op;
}

AddInsert insert_op(Id track, Id insert, uint8_t slot) {
    AddInsert op;
    op.track = track;
    op.insert = insert;
    op.slot = slot;
    op.plugin = PluginRef{PluginFormat::Lv2, "urn:sonora:test#crash", "crash", "test"};
    return op;
}

// Tracks A (100: inserts 500 in slot A, 501 in slot C) and B (102: insert
// 502 in slot J).
Snapshot two_tracks() {
    History h(new_session(SessionSettings{}));
    std::string e;
    bool ok = h.apply(track_op(100, 101, "A"), e);
    ok = h.apply(track_op(102, 103, "B"), e) && ok;
    ok = h.apply(insert_op(100, 500, 0), e) && ok;
    ok = h.apply(insert_op(100, 501, 2), e) && ok;
    ok = h.apply(insert_op(102, 502, 9), e) && ok;
    CHECK(ok);
    return h.current();
}

void gathers_by_slot_and_track() {
    std::printf("gathers_by_slot_and_track\n");
    FakeCounts f;
    f.unmapped[501] = 4;
    f.unmapped[502] = 1;
    f.refused[500] = 2;
    f.lost[100] = 5;
    f.lost[999] = 8;   // a track the document does not have
    const Snapshot doc = two_tracks();
    const std::vector<TrackPluginCounts> c = gather_plugin_counts(&f, doc, 3);
    CHECK(c.size() == 3);
    CHECK(c[0].touches_unmapped[2] == 4 && c[0].touches_unmapped[0] == 0);
    CHECK(c[0].work_refused[0] == 2);
    CHECK(c[0].touches_lost == 5);
    CHECK(c[1].touches_unmapped[9] == 1 && c[1].touches_lost == 0);
    CHECK(c[2].touches_lost == 0);   // an engine track past the document
    f.unmapped[501] = uint64_t{1} << 40;
    CHECK(gather_plugin_counts(&f, doc, 3)[0].touches_unmapped[2] == UINT32_MAX);
    const std::vector<TrackPluginCounts> none = gather_plugin_counts(nullptr, doc, 2);
    CHECK(none.size() == 2 && none[0].touches_lost == 0 && none[0].touches_unmapped[2] == 0);
    // The buffer a turn keeps: refilled in place (same storage), nothing of
    // the last turn left in it.
    std::vector<TrackPluginCounts> kept;
    gather_plugin_counts_into(kept, &f, doc, 3);
    const TrackPluginCounts* storage = kept.data();
    CHECK(kept[0].touches_lost == 5);
    f.lost[100] = 0;
    gather_plugin_counts_into(kept, nullptr, doc, 2);
    CHECK(kept.data() == storage && kept.size() == 2 && kept[0].touches_lost == 0 && kept[0].touches_unmapped[2] == 0);
}

void reaches_a_reader() {
    std::printf("reaches_a_reader\n");
    std::error_code ec;
    std::filesystem::remove_all(kDir, ec);
    SessionConfig cfg;
    cfg.dir = kDir;
    cfg.track_count = 2;
    cfg.ring_seconds = 0.1;
    {
        Session s(cfg);
        s.create_dirs();
        api::StateBlockMemory mem(2);
        api::StateWriter w;
        CHECK(w.init(mem.data(), mem.bytes(), 2, 2, 10'000'000));
        StatePublisher pub(s, nullptr, w, 10'000'000);
        api::StateView v;
        std::string error;
        CHECK(v.attach(mem.data(), mem.bytes(), error));

        FakeCounts f;
        f.unmapped[501] = 3;
        f.refused[502] = 6;
        f.lost[100] = 7;
        f.lost[102] = 2;
        f.latency[501] = 736;
        const Snapshot doc = two_tracks();
        publish_plugin_counts(gather_plugin_counts(&f, doc, 2), pub);
        pub.publish_once();
        api::TrackSnapshot a = v.track(0);
        const api::TrackSnapshot b = v.track(1);
        CHECK(!a.stale && !b.stale);
        CHECK(a.inserts[2].touches_unmapped == 3);
        CHECK(a.inserts[2].latency_frames == 736 && a.inserts[0].latency_frames == 0);
        CHECK(a.touches_lost == 7 && b.touches_lost == 2);
        CHECK(b.inserts[9].work_refused == 6 && b.inserts[9].touches_unmapped == 0);

        // A session opened afresh: hosting's counts start from 0 again.
        FakeCounts fresh;
        publish_plugin_counts(gather_plugin_counts(&fresh, doc, 2), pub);
        pub.publish_once();
        a = v.track(0);
        CHECK(a.inserts[2].touches_unmapped == 0 && a.touches_lost == 0);
        CHECK(a.inserts[2].latency_frames == 0);
        CHECK(v.track(1).inserts[9].work_refused == 0);
    }
    std::filesystem::remove_all(kDir, ec);
}

void latency_of_one_insert() {
    plugin::control::Loaded l;
    l.instances.resize(2);
    l.instances[0].latency_frames = 64;
    l.instances[1].latency_frames = 736;
    l.latency_frames = 128 + 64 + 736;   // the host's block and both
    CHECK(insert_latency(l, 928, 0) == 64u && insert_latency(l, 928, 1) == 736u);
    CHECK(!insert_latency(l, 928, 2));
    // One of the two moved, and the host does not say which.
    CHECK(!insert_latency(l, 1000, 0) && !insert_latency(l, 1000, 1));
    // Alone, it is the one that moved.
    l.instances.resize(1);
    l.latency_frames = 128 + 64;
    CHECK(insert_latency(l, 128 + 500, 0) == 500u);
    CHECK(!insert_latency(l, 100, 0));
}

void memlock_notice_is_actionable() {
    CHECK(memlock_failure_notice(0).empty());
    const std::string one = memlock_failure_notice(1);
    CHECK(one.find("RLIMIT_MEMLOCK") != std::string::npos && one.find("1 region)") != std::string::npos);
    CHECK(one.find("limits.d") != std::string::npos);
    CHECK(memlock_failure_notice(3).find("3 regions") != std::string::npos);
}

}  // namespace

int main() {
    latency_of_one_insert();
    memlock_notice_is_actionable();
    gathers_by_slot_and_track();
    reaches_a_reader();
    if (failures) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::printf("ok\n");
    return 0;
}
