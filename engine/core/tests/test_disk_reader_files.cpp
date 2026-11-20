// SPDX-License-Identifier: GPL-3.0-or-later
//
// The source files the disk reader holds open (engine.playback.disk_read):
// a bounded number, independent of the session's size. A session with more
// sources than the process may open still plays; play, stop and locate
// cycles leave the count flat; a source no plan names any more is closed.
// The owner's session reached RLIMIT_NOFILE (1024) with one descriptor per
// take file and refused playback with EMFILE.
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <sys/resource.h>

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
constexpr uint32_t kSources = 200;
constexpr uint32_t kMaxOpen = 16;
constexpr int64_t kSegment = 2 * kChunk;

int open_fds() {
    DIR* d = ::opendir("/proc/self/fd");
    if (d == nullptr) return -1;
    int n = 0;
    while (::readdir(d) != nullptr) ++n;
    ::closedir(d);
    return n - 3;   // ".", ".." and the directory's own descriptor
}

std::string source_path(uint32_t i) { return "test_disk_reader_files_" + std::to_string(i) + ".wav"; }

ReaderConfig config() {
    ReaderConfig c;
    c.chunk_frames = kChunk;
    c.window_frames = static_cast<int64_t>(kSources) * kSegment;
    c.pool_chunks = kSources * 4;
    c.max_sources = kSources;
    c.max_open_files = kMaxOpen;
    c.max_coalesce = 8;
    c.wake_ms = 1;
    return c;
}

// One region per source, end to end on one track.
PlaybackPlan* plan_of(PlanExchange& x, uint32_t count) {
    std::vector<SegmentSpec> specs;
    for (uint32_t i = 0; i < count; ++i) {
        SegmentSpec s;
        s.start = static_cast<int64_t>(i) * kSegment;
        s.end = s.start + kSegment;
        s.source_slot = i;
        specs.push_back(s);
    }
    return make_plan(x.next_epoch(), 1, specs, kChunk);
}

int test_more_sources_than_the_process_may_open() {
    for (uint32_t i = 0; i < kSources; ++i) CHECK(write_source(source_path(i), i % 50, 1, kSegment));
    const int base = open_fds();
    CHECK(base >= 0);

    rlimit saved{};
    CHECK(::getrlimit(RLIMIT_NOFILE, &saved) == 0);
    rlimit low = saved;
    low.rlim_cur = static_cast<rlim_t>(base + 3 + 2 * kMaxOpen);
    CHECK(::setrlimit(RLIMIT_NOFILE, &low) == 0);

    int failed = 0;
    {
        PlanExchange x;
        Transport t(48000);
        DiskReader r(config(), x, t);
        std::string error;
        for (uint32_t i = 0; i < kSources; ++i) {
            uint32_t slot = 0;
            if (!r.add_source(source_path(i), slot, error)) {
                std::printf("add_source %u: %s\n", i, error.c_str());
                failed = 1;
                break;
            }
        }
        if (!failed) {
            PlaybackPlan* p = plan_of(x, kSources);
            std::vector<PlaybackPlan*> plans{p};
            // Play, stop and locate, over and over: the count stays flat.
            for (int cycle = 0; cycle < 5 && !failed; ++cycle) {
                const uint64_t gen = r.serve(p, nullptr, cycle * kSegment, cycle + 1);
                r.run_pass();
                const int during = open_fds() - base;
                std::printf("cycle %d: %d source fds while playing, %llu read errors\n", cycle,
                            during, static_cast<unsigned long long>(r.read_errors()));
                if (r.resident() != gen || r.read_errors() != 0 || during > static_cast<int>(kMaxOpen)) {
                    failed = 1;
                }
                r.serve(nullptr, nullptr);
                r.run_pass();
                // A rebuilt plan, as an edit or a new Play brings.
                PlaybackPlan* q = plan_of(x, kSources);
                plans.push_back(q);
                p = q;
            }
            // Removed from every plan: nothing of it stays open.
            r.serve(nullptr, nullptr);
            r.run_pass();
            const int after = open_fds() - base;
            std::printf("after the last stop: %d source fds\n", after);
            if (after != 0) failed = 1;
            for (PlaybackPlan* q : plans) sonora::destroy_plan(q);
        }
    }
    CHECK(::setrlimit(RLIMIT_NOFILE, &saved) == 0);
    CHECK(open_fds() == base);
    for (uint32_t i = 0; i < kSources; ++i) std::remove(source_path(i).c_str());
    CHECK(failed == 0);
    return 0;
}

// A region deleted by an edit: the plan without it closes its file.
int test_source_dropped_by_an_edit_is_closed() {
    CHECK(write_source(source_path(0), 1, 1, kSegment));
    CHECK(write_source(source_path(1), 2, 1, kSegment));
    const int base = open_fds();
    PlanExchange x;
    Transport t(48000);
    DiskReader r(config(), x, t);
    std::string error;
    uint32_t slot = 0;
    CHECK(r.add_source(source_path(0), slot, error));
    CHECK(r.add_source(source_path(1), slot, error));
    PlaybackPlan* both = plan_of(x, 2);
    PlaybackPlan* first = plan_of(x, 1);
    r.serve(both, nullptr);
    r.run_pass();
    CHECK(open_fds() - base == 2);
    r.serve(first, nullptr);
    r.run_pass();
    CHECK(open_fds() - base == 1);
    r.serve(nullptr, nullptr);
    r.run_pass();
    CHECK(open_fds() == base);
    sonora::destroy_plan(both);
    sonora::destroy_plan(first);
    std::remove(source_path(0).c_str());
    std::remove(source_path(1).c_str());
    return 0;
}

// An untitled session named by its first Save: its folder is renamed under
// the reader (ADR-0018 §3). A source not open at the rename (never read yet,
// or closed since) is opened under the folder's new name;
// with the old one every read of it failed and its regions played silence.
int test_source_reopened_after_the_folder_is_renamed() {
    const std::string from = "test_disk_reader_files_untitled";
    const std::string to = "test_disk_reader_files_named";
    CHECK(::mkdir(from.c_str(), 0700) == 0);
    const std::string file = "/" + source_path(0);
    CHECK(write_source(from + file, 3, 1, kSegment));
    PlanExchange x;
    Transport t(48000);
    DiskReader r(config(), x, t);
    std::string error;
    uint32_t slot = 0;
    // A take that closed and was never played back before the Save.
    CHECK(r.add_source(from + file, slot, error));
    CHECK(r.open_files() == 0);

    CHECK(std::rename(from.c_str(), to.c_str()) == 0);
    r.folder_renamed(from, to);
    PlaybackPlan* after = plan_of(x, 1);
    const uint64_t gen = r.serve(after, nullptr);
    r.run_pass();
    std::printf("after the rename: %llu read errors, resident %d\n",
                static_cast<unsigned long long>(r.read_errors()), r.resident() == gen ? 1 : 0);
    const bool ok = r.read_errors() == 0 && r.resident() == gen;
    r.serve(nullptr, nullptr);
    r.run_pass();
    sonora::destroy_plan(after);
    std::remove((to + file).c_str());
    ::rmdir(to.c_str());
    CHECK(ok);
    return 0;
}

}  // namespace

int main() {
    if (test_more_sources_than_the_process_may_open()) return 1;
    if (test_source_dropped_by_an_edit_is_closed()) return 1;
    if (test_source_reopened_after_the_folder_is_renamed()) return 1;
    std::printf("disk_reader_files: ok\n");
    return 0;
}
