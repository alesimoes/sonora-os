// SPDX-License-Identifier: GPL-3.0-or-later
//
// The dropout log: what the audio thread hands off, and the lines made of it.
// Driven by poll() with its own clock; no thread, no sleep.
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "sonora/dropout_log.h"

#define CHECK(c)                                                           \
    do {                                                                   \
        if (!(c)) {                                                        \
            std::fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); \
            std::exit(1);                                                  \
        }                                                                  \
    } while (0)

namespace {

using sonora::BlockStampTap;
using sonora::DropoutCounts;
using sonora::DropoutLogger;

constexpr uint64_t kMs = 1'000'000;

struct Inner final : sonora::backend::ProcessCallback {
    int calls = 0;
    void process(const sonora::backend::AudioBlock&) noexcept SONORA_RT override { ++calls; }
};

void run_block(BlockStampTap& tap, uint64_t at_ns) {
    sonora::backend::AudioBlock b{};
    b.nframes = 480;
    b.callback_ns = at_ns;
    tap.process(b);
}

bool has(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }

struct Rig {
    Inner inner;
    BlockStampTap tap{inner};
    DropoutCounts counts;
    sonora::SessionActivity activity;
    std::vector<std::string> lines;
    DropoutLogger log{tap, sources()};

    sonora::DropoutLogSources sources() {
        sonora::DropoutLogSources s;
        s.counts = [this]() { return counts; };
        s.wall_time = []() { return std::string("12:00:00"); };
        s.system_load = []() { return std::string("3.5"); };
        s.write = [this](const std::string& line) { lines.push_back(line); };
        s.activity = &activity;
        return s;
    }
};

void full_ring_counts_and_still_runs_the_engine() {
    Inner inner;
    BlockStampTap tap(inner);
    const int blocks = static_cast<int>(BlockStampTap::kCapacity) + 10;
    for (int i = 0; i < blocks; ++i) run_block(tap, 0);
    CHECK(inner.calls == blocks);
    CHECK(tap.untraced() >= 10);
}

void quiet_run_writes_nothing() {
    Rig r;
    run_block(r.tap, 10 * kMs);
    r.log.poll(20 * kMs);
    r.log.poll(5000 * kMs, true);
    CHECK(r.lines.empty());
}

void an_xrun_is_written_with_its_context() {
    Rig r;
    int first = 0, second = 0;
    r.activity.tick(&first, 0, 1000 * kMs);
    r.log.poll(1000 * kMs);
    r.activity.tick(&second, 7, 8000 * kMs);
    r.log.poll(8000 * kMs);
    run_block(r.tap, 15990 * kMs);
    run_block(r.tap, 16054 * kMs);
    r.counts.xruns = 1;
    r.log.poll(16100 * kMs);
    r.log.poll(16200 * kMs);
    CHECK(r.lines.size() == 1);
    const std::string& l = r.lines[0];
    CHECK(has(l, "at 12:00:00"));
    CHECK(has(l, "+1 xrun (1 total)"));
    CHECK(has(l, "block 480 frames at 48000 Hz (10.0 ms)"));
    CHECK(has(l, "worst callback gap 64.0 ms"));
    CHECK(has(l, "8.1 s after the session was opened"));
    CHECK(has(l, "7 plug-ins loading"));
    CHECK(has(l, "control thread last ran 8100.0 ms ago"));
    CHECK(has(l, "system load 3.5"));
    CHECK(!has(l, "overrun"));
}

void a_burst_is_one_line_a_second_and_the_rest_at_the_end() {
    Rig r;
    r.counts.capture_overruns = 2;
    r.log.poll(1000 * kMs);
    r.log.poll(1100 * kMs);
    r.counts.capture_overruns = 5;
    r.log.poll(1120 * kMs);
    r.log.poll(1300 * kMs);
    CHECK(r.lines.size() == 1);
    r.log.poll(2100 * kMs);
    CHECK(r.lines.size() == 2);
    CHECK(has(r.lines[1], "+3 disk capture overrun (5 total)"));
    r.counts.playback_misses = 1;
    r.log.poll(2120 * kMs, true);
    CHECK(r.lines.size() == 3);
    CHECK(has(r.lines[2], "+1 disk playback miss"));
}

void a_counter_that_starts_over_is_followed() {
    Rig r;
    r.counts.xruns = 9;
    r.log.poll(1000 * kMs);
    r.log.poll(1100 * kMs);
    r.counts.xruns = 0;
    r.log.poll(3000 * kMs);
    r.counts.xruns = 1;
    r.log.poll(5000 * kMs);
    r.log.poll(5100 * kMs);
    CHECK(r.lines.size() == 2);
    CHECK(has(r.lines[1], "+1 xrun (1 total)"));
}

// A backend counts an xrun before the callback that was late has run.
void the_line_waits_for_the_late_block() {
    Rig r;
    run_block(r.tap, 1000 * kMs);
    r.log.poll(1000 * kMs);
    r.counts.xruns = 1;
    r.log.poll(1020 * kMs);
    CHECK(r.lines.empty());
    run_block(r.tap, 1064 * kMs);
    r.log.poll(1064 * kMs);
    r.log.poll(1200 * kMs);
    CHECK(r.lines.size() == 1);
    CHECK(has(r.lines[0], "worst callback gap 64.0 ms"));
}

// The device closes, and its count with it, before the line was written.
void a_held_line_outlives_its_counter() {
    Rig r;
    r.counts.xruns = 2;
    r.log.poll(1000 * kMs);
    r.counts.xruns = 0;
    r.log.poll(1020 * kMs);
    r.log.poll(1200 * kMs);
    CHECK(r.lines.size() == 1);
    CHECK(has(r.lines[0], "+2 xrun (2 total)"));
}

}  // namespace

int main() {
    the_line_waits_for_the_late_block();
    a_held_line_outlives_its_counter();
    full_ring_counts_and_still_runs_the_engine();
    quiet_run_writes_nothing();
    an_xrun_is_written_with_its_context();
    a_burst_is_one_line_a_second_and_the_rest_at_the_end();
    a_counter_that_starts_over_is_followed();
    std::puts("dropout log: ok");
    return 0;
}
