// SPDX-License-Identifier: GPL-3.0-or-later
//
// The click under plug-in delay compensation (ADR-0019, update 2026-12-03):
// the mix reaches the outputs the plan's compensation after the playhead,
// so the click sounds that much later too, from a roll's start, through a
// playback loop's wrap and in a count-off; with no compensation it is where
// it always was. No heap touched by process().
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#define PLAYBACK_TEST_COUNT_HEAP 1
#include "playback_test.h"
#include "sonora/click.h"
#include "sonora/session.h"

namespace {

namespace fs = std::filesystem;
using playback_test::heap_untouched;
using playback_test::reset_heap_counts;
using sonora::ClickSegment;
using sonora::PlaybackPlan;
using sonora::Session;
using sonora::TransportState;

constexpr uint32_t kBlock = 64;
constexpr uint32_t kQuarter = 960000;

struct Rig {
    fs::path dir;
    std::unique_ptr<Session> session;

    explicit Rig(const std::string& name) {
        dir = fs::temp_directory_path() / ("sonora_test_click_pdc_" + name);
        fs::remove_all(dir);
        sonora::SessionConfig cfg;
        cfg.dir = dir.string();
        cfg.track_count = 1;
        cfg.format = sonora::WavWriter::Format::Float32;
        cfg.ring_seconds = 1.0;
        cfg.playback.chunk_frames = 256;
        cfg.playback.window_seconds = 0.02;
        cfg.playback.pool_chunks = 64;
        cfg.playback.max_block_frames = 256;
        session = std::make_unique<Session>(cfg);
        session->create_dirs();
        session->tracks()[0]->set_monitor(sonora::Track::Monitor::Off);
    }
    ~Rig() {
        session.reset();
        std::error_code ec;
        fs::remove_all(dir, ec);
    }
};

ClickSegment four_four(uint64_t bpm) {
    ClickSegment c;
    c.beat_ticks = kQuarter;
    c.num = bpm;
    c.den = 3;
    c.beats = uint64_t{1} << 30;
    c.beats_per_bar = 4;
    return c;
}

// The plan's compensation is all the click reads of the graph's latency.
bool publish(Session& s, uint32_t compensation) {
    sonora::PlanSizes sizes;
    sizes.tracks = 1;
    sizes.nodes = 3;
    sizes.edges = 2;
    sizes.click_segments = 1;
    PlaybackPlan* p = sonora::create_plan(sizes);
    p->epoch = s.plans().next_epoch();
    p->chunk_frames = 256;
    p->pan_exponent = 0.5f;
    p->tracks[0].channels = 1;
    sonora::layout_monitor_graph(*p);
    p->click[0] = four_four(120);
    p->compensation_frames = compensation;
    return playback_test::publish_plan(s, p);
}

// One block; the output frames at which a click starts, counted from the
// first block run by this rig (`out` frames so far).
void run(Session& s, uint64_t& out, std::vector<uint64_t>& onsets, const float* in = nullptr) {
    std::vector<float> l(kBlock, -1.0f), r(kBlock, -1.0f);
    float* outs[2] = {l.data(), r.data()};
    const float* ins[1] = {in};
    sonora::backend::AudioBlock b{};
    b.inputs = ins;
    b.input_count = 1;
    b.outputs = outs;
    b.output_count = 2;
    b.nframes = kBlock;
    playback_test::t_counting = true;
    s.process(b);
    playback_test::t_counting = false;
    const sonora::Click& c = s.click();
    for (uint32_t i = 0; i < kBlock; ++i) {
        if (l[i] == c.accent_peak() || l[i] == c.beat_peak()) onsets.push_back(out + i);
    }
    out += kBlock;
}

bool same(const std::vector<uint64_t>& got, const std::vector<uint64_t>& want) {
    if (got == want) return true;
    std::fprintf(stderr, "  %zu onsets, expected %zu:", got.size(), want.size());
    for (const uint64_t g : got) std::fprintf(stderr, " %llu", static_cast<unsigned long long>(g));
    std::fprintf(stderr, "\n");
    return false;
}

// Rolled from `from` under a loop [12000, 60000) (none if `looped` is
// false): the output frames of the first `count` clicks, from the roll.
std::vector<uint64_t> rolled(uint32_t compensation, uint64_t from, bool looped, std::size_t count) {
    Rig rig("roll_" + std::to_string(compensation) + (looped ? "_loop" : ""));
    Session& s = *rig.session;
    std::vector<uint64_t> got;
    if (!publish(s, compensation)) return {~uint64_t{0}};
    s.click().set_on(true);
    uint64_t out = 0;
    if (looped) {
        std::string error;
        if (!s.set_loop(12000, 60000, &error)) return {~uint64_t{0}};
        s.reader().run_pass();
        s.pump_loop();
    }
    s.post_locate(from);
    run(s, out, got);
    got.clear();
    reset_heap_counts();
    s.play();
    const uint64_t rolled_from = out;
    for (int n = 0; n < 4000 && got.size() < count; ++n) run(s, out, got);
    if (!heap_untouched()) return {~uint64_t{1}};
    for (uint64_t& g : got) g -= rolled_from;
    return got;
}

// From 0, beats every 24000 frames: each heard the compensation later.
int test_click_follows_the_compensation() {
    CHECK(same(rolled(0, 0, false, 3), {0, 24000, 48000}));
    CHECK(same(rolled(1000, 0, false, 3), {1000, 25000, 49000}));
    // A roll from mid-beat: the beat at 24000 is heard 1000 frames after
    // the playhead passes it, nothing before the roll's start sounds.
    CHECK(same(rolled(1000, 23500, false, 2), {1500, 25500}));
    return 0;
}

// Loop [12000, 60000) from 40000: 48000, then after the wrap 24000 and
// 48000 again, each the compensation later in output frames.
int test_click_through_a_loop() {
    CHECK(same(rolled(0, 40000, true, 3), {8000, 32000, 56000}));
    CHECK(same(rolled(1000, 40000, true, 3), {9000, 33000, 57000}));
    return 0;
}

// A one-bar count-off from 5000: its beats and the take's first beat (at
// 24000, 19000 into the take) all heard the compensation later, while the
// hold and the take's start stay where they were.
int count_off(uint32_t compensation, std::vector<uint64_t>& got) {
    Rig rig("count_off_" + std::to_string(compensation));
    Session& s = *rig.session;
    CHECK(publish(s, compensation));
    sonora::Click& c = s.click();
    c.set_on(true);
    c.set_count_off(true);
    c.set_count_off_bars(1);
    s.tracks()[0]->set_rec_armed(true);
    s.disk().start();
    CHECK(s.post_locate(5000));
    uint64_t out = 0;
    run(s, out, got);
    got.clear();
    std::string error;
    CHECK(s.start_recording(1, &error));
    const uint64_t from = out;
    std::vector<float> in(kBlock, 0.0f);
    while (c.counting_off() || out == from) run(s, out, got, in.data());
    const uint64_t take_from = out;
    for (int b = 0; b < 600; ++b) run(s, out, got, in.data());
    CHECK(s.stop(&error));
    for (uint64_t& g : got) g -= from;
    got.push_back(take_from - from);
    return 0;
}

int test_count_off_follows_the_compensation() {
    std::vector<uint64_t> plain, lagged;
    CHECK(count_off(0, plain) == 0);
    CHECK(count_off(700, lagged) == 0);
    // Same hold, same take start (last entry); every click 700 later.
    CHECK(plain.size() == 6 && lagged.size() == plain.size());
    CHECK(lagged.back() == plain.back());
    for (std::size_t i = 0; i + 1 < plain.size(); ++i) CHECK(lagged[i] == plain[i] + 700);
    // The take starts one period after the count's last beat.
    CHECK(plain[4] - plain[3] == 24000 + 19000);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    const struct {
        const char* name;
        int (*fn)();
    } tests[] = {
        {"click_follows_the_compensation", test_click_follows_the_compensation},
        {"click_through_a_loop", test_click_through_a_loop},
        {"count_off_follows_the_compensation", test_count_off_follows_the_compensation},
    };
    for (const auto& t : tests) {
        const int r = t.fn();
        std::printf("%s %s\n", r == 0 ? "PASS" : "FAIL", t.name);
        failed += r;
    }
    return failed == 0 ? 0 : 1;
}
