// SPDX-License-Identifier: GPL-3.0-or-later
//
// The chunk pool sized for 128 tracks (ADR-0271, reader_pool_chunks()):
// a loop range changed while 128 tracks play holds three windows per track
// for the playing plan, and must still let the new loop start become
// resident; a locate with an edit pending on every track must land, and the
// edit publish after it. Neither may wait for ever.
#include <cstdio>
#include <string>
#include <vector>

#include "playback_test.h"
#include "sonora/disk_reader.h"

namespace {

using namespace playback_test;
using sonora::DiskReader;
using sonora::kNoChunk;
using sonora::LoopHold;
using sonora::PlanExchange;
using sonora::PlaybackPlan;
using sonora::ReaderConfig;
using sonora::Transport;

constexpr uint32_t kChunk = 256;
constexpr uint32_t kWindowChunks = 4;
constexpr uint32_t kTracks = 128;
constexpr int64_t kSourceChunks = 64;
// Enough for every window to be read a chunk run at a time, with a block
// between passes; a gate still closed after it never opens.
constexpr int kPassBound = 400;

ReaderConfig config() {
    ReaderConfig c;
    c.chunk_frames = kChunk;
    c.window_frames = kWindowChunks * kChunk;
    c.pool_chunks = sonora::reader_pool_chunks(kTracks, 1, kWindowChunks);
    c.max_sources = 2 * kTracks;
    c.max_coalesce = 8;
    c.wake_ms = 1;
    return c;
}

std::string source_path(uint32_t i) {
    return "test_reader_capacity_" + std::to_string(i) + ".wav";
}

bool add_sources(DiskReader& r, uint32_t count) {
    for (uint32_t i = 0; i < count; ++i) {
        if (!write_source(source_path(i), i, 1, kSourceChunks * kChunk)) return false;
        uint32_t slot = 0;
        std::string error;
        if (!r.add_source(source_path(i), slot, error) || slot != i) return false;
    }
    return true;
}

void remove_sources(uint32_t count) {
    for (uint32_t i = 0; i < count; ++i) std::remove(source_path(i).c_str());
}

// One region per track, from source `first + track`, over the whole timeline.
PlaybackPlan* plan_from(PlanExchange& x, uint32_t first) {
    std::vector<SegmentSpec> specs(kTracks);
    for (uint32_t t = 0; t < kTracks; ++t) {
        specs[t].track = t;
        specs[t].end = 60 * kChunk;
        specs[t].source_slot = first + t;
    }
    return make_plan(x.next_epoch(), kTracks, specs, kChunk);
}

// Passes with a block between each, so unlinked buffers become reusable.
template <typename Done>
bool pass_until(DiskReader& r, PlanExchange& x, Done done) {
    for (int i = 0; i < kPassBound; ++i) {
        if (done()) return true;
        r.run_pass();
        x.acquire();
    }
    return done();
}

bool window_linked(const PlaybackPlan& p, int64_t from_chunk, int64_t to_chunk) {
    for (uint32_t si = 0; si < p.segment_count; ++si) {
        const sonora::PlanSegment& s = p.segments[si];
        for (int64_t k = from_chunk; k < to_chunk; ++k) {
            const uint32_t slot = s.first_chunk_slot[0] + static_cast<uint32_t>(k);
            if (p.chunk_slots[slot].load() == kNoChunk) return false;
        }
    }
    return true;
}

// Old loop [8, 48) chunks held and playing at chunk 40; the range moves to
// [20, 56). Until the wrap takes it, the playing plan needs the playhead's
// window, the old start's and the new start's: 3 x 128 windows.
int test_loop_change_on_128_tracks_becomes_resident() {
    PlanExchange x;
    Transport t(48000);
    DiskReader r(config(), x, t);
    CHECK(add_sources(r, kTracks));
    PlaybackPlan* p = plan_from(x, 0);
    CHECK(x.publish(p));
    t.set_playhead(40 * kChunk);
    r.serve(p, nullptr);
    const LoopHold old_loop{8 * kChunk, 48 * kChunk};
    const uint64_t held = r.hold_loop(old_loop);
    CHECK(pass_until(r, x, [&] { return r.playing_resident() >= held; }));

    const LoopHold new_loop{20 * kChunk, 56 * kChunk};
    const uint64_t gen = r.hold_loop(new_loop, old_loop, t.loops_applied() + 1);
    CHECK(pass_until(r, x, [&] { return r.playing_resident() >= gen; }));
    CHECK(r.resident() >= gen);
    CHECK(window_linked(*p, 20, 20 + kWindowChunks));
    CHECK(window_linked(*p, 8, 8 + kWindowChunks));
    CHECK(window_linked(*p, 40, 40 + kWindowChunks));

    r.serve(nullptr, nullptr);
    r.run_pass();
    remove_sources(kTracks);
    return 0;
}

// An edit on every track, from other sources, so it shares no chunk: the
// two plans at the playhead and at a locate target need 4 x 128 windows,
// more than the pool. The locate lands on the playing plan's windows; the
// edit is published once it fits at the new playhead.
int test_locate_with_edit_pending_on_128_tracks_lands() {
    PlanExchange x;
    Transport t(48000);
    DiskReader r(config(), x, t);
    CHECK(add_sources(r, 2 * kTracks));
    PlaybackPlan* p = plan_from(x, 0);
    PlaybackPlan* q = plan_from(x, kTracks);
    CHECK(x.publish(p));
    t.set_playhead(40 * kChunk);
    const uint64_t first = r.serve(p, q);
    CHECK(pass_until(r, x, [&] { return r.resident() >= first; }));

    const int64_t target = 4 * kChunk;
    const uint64_t locate = r.serve(p, q, target, t.locates_applied() + 1);
    CHECK(pass_until(r, x, [&] { return r.playing_resident() >= locate; }));
    CHECK(window_linked(*p, 4, 4 + kWindowChunks));
    // The transport applies it, as the callback does.
    t.set_playhead(static_cast<uint64_t>(target));
    t.note_locate();
    const uint64_t after = r.serve(p, q);
    CHECK(pass_until(r, x, [&] { return r.resident() >= after; }));
    CHECK(window_linked(*q, 4, 4 + kWindowChunks));

    r.serve(nullptr, nullptr);
    r.run_pass();
    sonora::destroy_plan(q);
    remove_sources(2 * kTracks);
    return 0;
}

}  // namespace

int main() {
    if (test_loop_change_on_128_tracks_becomes_resident() != 0) return 1;
    if (test_locate_with_edit_pending_on_128_tracks_lands() != 0) return 1;
    std::printf("reader_capacity: ok\n");
    return 0;
}
