// SPDX-License-Identifier: GPL-3.0-or-later
//
// The disk reader and missing media (ADR-0301): a plan with a hole where a
// missing source's clip was is served whole, with no read error; a source
// whose file goes away after it was registered fails its reads, which are
// counted, and leaves its chunk slots unlinked, which the audio thread
// plays as silence and counts as misses (Session::playback_misses()). The
// reader never blocks or throws on it, pass after pass.
#include <cstdio>
#include <string>
#include <vector>

#include "playback_test.h"
#include "sonora/disk_reader.h"

namespace {

using namespace playback_test;
using sonora::DiskReader;
using sonora::PlanExchange;
using sonora::PlaybackPlan;
using sonora::ReaderConfig;
using sonora::Transport;

constexpr uint32_t kChunk = 256;
constexpr int64_t kSegment = 2 * kChunk;

std::string source_path(uint32_t i) { return "test_disk_reader_lost_" + std::to_string(i) + ".wav"; }

ReaderConfig config() {
    ReaderConfig c;
    c.chunk_frames = kChunk;
    c.window_frames = 16 * kChunk;
    c.pool_chunks = 64;
    c.max_sources = 4;
    c.max_open_files = 4;
    c.max_coalesce = 8;
    c.wake_ms = 1;
    return c;
}

PlaybackPlan* plan_of(PlanExchange& x, const std::vector<std::pair<int64_t, uint32_t>>& at) {
    std::vector<SegmentSpec> specs;
    for (const auto& [start, source] : at) {
        SegmentSpec s;
        s.start = start;
        s.end = start + kSegment;
        s.source_slot = source;
        specs.push_back(s);
    }
    return make_plan(x.next_epoch(), 1, specs, kChunk);
}

bool all_slots(const PlaybackPlan& p, bool linked) {
    for (uint32_t i = 0; i < p.chunk_slot_count; ++i) {
        const bool is = p.chunk_slots[i].load() != sonora::kNoChunk;
        if (is != linked) return false;
    }
    return true;
}

int test_plan_with_a_hole_is_served() {
    CHECK(write_source(source_path(0), 1, 1, kSegment));
    CHECK(write_source(source_path(1), 2, 1, kSegment));
    PlanExchange x;
    Transport t(48000);
    DiskReader r(config(), x, t);
    std::string error;
    uint32_t slot = 0;
    CHECK(r.add_source(source_path(0), slot, error));
    CHECK(r.add_source(source_path(1), slot, error));
    // The clip between them, whose file is missing, has no segment.
    PlaybackPlan* p = plan_of(x, {{0, 0}, {4 * kChunk, 1}});
    const uint64_t gen = r.serve(p, nullptr);
    r.run_pass();
    std::printf("plan with a hole: resident %d, %llu read errors\n", r.resident() == gen ? 1 : 0,
                static_cast<unsigned long long>(r.read_errors()));
    const bool ok = r.resident() == gen && r.read_errors() == 0 && all_slots(*p, true);
    r.serve(nullptr, nullptr);
    r.run_pass();
    sonora::destroy_plan(p);
    std::remove(source_path(0).c_str());
    std::remove(source_path(1).c_str());
    CHECK(ok);
    return 0;
}

int test_file_lost_after_registration() {
    CHECK(write_source(source_path(2), 3, 1, kSegment));
    PlanExchange x;
    Transport t(48000);
    DiskReader r(config(), x, t);
    std::string error;
    uint32_t slot = 0;
    CHECK(r.add_source(source_path(2), slot, error));
    CHECK(r.open_files() == 0);
    std::remove(source_path(2).c_str());
    PlaybackPlan* p = plan_of(x, {{0, slot}});
    const uint64_t gen = r.serve(p, nullptr);
    r.run_pass();
    r.run_pass();
    std::printf("file lost: resident %d, %llu read errors\n", r.resident() == gen ? 1 : 0,
                static_cast<unsigned long long>(r.read_errors()));
    const bool ok = r.resident() != gen && r.read_errors() > 0 && all_slots(*p, false);
    r.serve(nullptr, nullptr);
    r.run_pass();
    sonora::destroy_plan(p);
    CHECK(ok);
    return 0;
}

}  // namespace

int main() {
    if (test_plan_with_a_hole_is_served()) return 1;
    if (test_file_lost_after_registration()) return 1;
    std::printf("disk_reader_lost: ok\n");
    return 0;
}
