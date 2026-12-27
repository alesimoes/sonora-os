// SPDX-License-Identifier: GPL-3.0-or-later
//
// A stereo track records and is heard on both its inputs (ADR-0391). The
// regression this pins: a stereo track's take held the left input alone, in a
// file of one channel (2026-12-27 mixer and recording review, item 1).
//
// The left input carries its playhead frame plus one and the right the same
// value negated, as 32-bit float: a lost, repeated, swapped or half-written
// frame is a wrong value.
#define PLAYBACK_TEST_COUNT_HEAP
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "playback_test.h"
#include "sonora/session.h"
#include "sonora/wav_reader.h"
#include "sonora/wav_recovery.h"

namespace {

namespace fs = std::filesystem;
using sonora::PlaybackPlan;
using sonora::Session;
using sonora::Track;

constexpr uint32_t kBlock = 64;

struct Rig {
    fs::path dir;
    std::unique_ptr<Session> session;
    std::vector<float> left = std::vector<float>(kBlock), right = left, out_l = left, out_r = left;

    explicit Rig(const std::string& name, int tracks = 1, double ring_seconds = 1.0) {
        dir = fs::temp_directory_path() / ("sonora_test_stereo_capture_" + name);
        fs::remove_all(dir);
        sonora::SessionConfig cfg;
        cfg.dir = dir.string();
        cfg.track_count = tracks;
        cfg.format = sonora::WavWriter::Format::Float32;
        cfg.ring_seconds = ring_seconds;
        cfg.playback.chunk_frames = 256;
        cfg.playback.window_seconds = 0.02;
        cfg.playback.pool_chunks = 64;
        cfg.playback.max_block_frames = 256;
        session = std::make_unique<Session>(cfg);
        session->create_dirs();
        for (auto& t : session->tracks()) {
            t->set_monitor(Track::Monitor::Off);
            t->set_rec_armed(true);
        }
        session->tracks()[0]->set_inputs(0, 1, 2);
    }
    ~Rig() {
        session.reset();
        std::error_code ec;
        fs::remove_all(dir, ec);
    }

    void block() {
        const uint64_t at = session->transport().playhead();
        for (uint32_t i = 0; i < kBlock; ++i) {
            left[i] = static_cast<float>(at + i + 1);
            right[i] = -left[i];
        }
        const float* ins[2] = {left.data(), right.data()};
        float* outs[2] = {out_l.data(), out_r.data()};
        sonora::backend::AudioBlock b{};
        b.inputs = ins;
        b.input_count = 2;
        b.outputs = outs;
        b.output_count = 2;
        b.nframes = kBlock;
        playback_test::t_counting = true;
        session->process(b);
        playback_test::t_counting = false;
    }

    // The path of each closed file, by take and track.
    std::map<std::pair<int, int>, std::string> closed() {
        std::map<std::pair<int, int>, std::string> out;
        for (const Session::ClosedTake& t : session->closed_takes()) {
            for (const auto& f : t.files) out[{f.take, f.track}] = f.path;
        }
        return out;
    }
};

struct Wave {
    uint16_t channels = 0;
    int64_t frames = 0;
    uint64_t at = 0;
    std::vector<float> data;
};

Wave wave(const std::string& path) {
    Wave w;
    sonora::WavReader r;
    std::string error;
    if (!r.open(path, error)) {
        std::fprintf(stderr, "  %s: %s\n", path.c_str(), error.c_str());
        return w;
    }
    w.channels = r.channels();
    w.frames = r.frames();
    w.at = r.time_reference();
    w.data.resize(static_cast<std::size_t>(w.frames) * w.channels);
    if (r.read(0, w.frames, w.data.data()) != w.frames) w.channels = 0;
    return w;
}

// Every frame is both sides of one input frame, counting up from `first`.
bool both_sides_from(const Wave& w, float first) {
    if (w.channels != 2) return false;
    for (std::size_t f = 0; f < static_cast<std::size_t>(w.frames); ++f) {
        const float want = first + static_cast<float>(f);
        if (w.data[2 * f] != want || w.data[2 * f + 1] != -want) {
            std::fprintf(stderr, "  frame %zu: %g %g, want %g\n", f, w.data[2 * f],
                         w.data[2 * f + 1], want);
            return false;
        }
    }
    return true;
}

// Beside a mono track, which still gets its one channel.
int test_both_inputs_reach_the_file() {
    Rig rig("both", 2);
    Session& s = *rig.session;
    s.tracks()[1]->set_inputs(1, Track::kNoInput, 1);
    s.disk().start();
    std::string error;
    CHECK(s.start_recording(1, &error));
    playback_test::reset_heap_counts();
    for (int b = 0; b < 50; ++b) rig.block();
    CHECK(playback_test::heap_untouched());
    CHECK(s.stop(&error));
    CHECK(s.disk().total_overruns() == 0 && s.disk().dropped_samples() == 0);
    auto files = rig.closed();
    CHECK(files.size() == 2);
    const Wave stereo = wave(files[{1, 0}]);
    CHECK(stereo.frames == 50 * kBlock && both_sides_from(stereo, 1.0f));
    const Wave mono = wave(files[{1, 1}]);
    CHECK(mono.channels == 1 && mono.frames == 50 * kBlock);
    CHECK(mono.data.front() == -1.0f && mono.data.back() == -static_cast<float>(50 * kBlock));
    return 0;
}

// Opened and closed inside a block, at the frame.
int test_a_punch_cuts_both_sides_at_the_frame() {
    Rig rig("punch");
    Session& s = *rig.session;
    s.disk().start();
    sonora::PunchRange range;
    range.capture_from = range.monitor_in = 1000;
    range.capture_to = range.monitor_out = 1500;
    std::string error;
    CHECK(s.start_punch(1, range, &error));
    for (int b = 0; b < 40; ++b) rig.block();
    CHECK(s.stop(&error));
    auto files = rig.closed();
    const Wave w = wave(files[{1, 0}]);
    CHECK(w.at == 1000 && w.frames == 500 && both_sides_from(w, 1001.0f));
    return 0;
}

// The ring counts samples and the wrap list frames of the file.
int test_loop_wraps_are_in_frames() {
    constexpr uint32_t kL = 300;
    Rig rig("loop");
    Session& s = *rig.session;
    s.disk().start();
    sonora::LoopRange loop;
    loop.from = 1024;
    loop.to = 1024 + 2048;
    loop.start = 0;
    loop.latency = kL;
    std::string error;
    CHECK(s.start_loop(1, loop, &error));
    for (int b = 0; b < 120; ++b) rig.block();
    CHECK(s.stop(&error));
    const std::vector<Session::ClosedTake> closed = s.closed_takes();
    CHECK(closed.size() == 1 && closed[0].files.size() == 1);
    CHECK(closed[0].files[0].frames == 120 * kBlock);
    const auto& wraps = closed[0].files[0].wraps;
    CHECK(wraps.size() >= 2);
    CHECK(wraps[0] == 3072 + kL && wraps[1] == 3072 + 2048 + kL);
    return 0;
}

// The disk thread stalled until the ring is full: frames are lost and
// counted, never one side of one.
int test_an_overrun_keeps_the_sides_together() {
    Rig rig("overrun", 1, 0.005);
    Session& s = *rig.session;
    const std::size_t holds = s.tracks()[0]->capture_ring().write_space() / 2;
    CHECK(holds > kBlock && holds % kBlock != 0);
    std::string error;
    CHECK(s.start_recording(1, &error));
    const auto blocks = static_cast<int>(holds / kBlock) + 2;
    for (int b = 0; b < blocks; ++b) rig.block();
    CHECK(s.tracks()[0]->overruns() == 2);
    s.disk().drain_once();
    rig.block();
    CHECK(s.stop(&error));
    auto files = rig.closed();
    const Wave w = wave(files[{1, 0}]);
    CHECK(w.channels == 2 && w.frames == static_cast<int64_t>(holds + kBlock));
    for (std::size_t f = 0; f < static_cast<std::size_t>(w.frames); ++f) {
        CHECK(w.data[2 * f] > 0.0f && w.data[2 * f + 1] == -w.data[2 * f]);
    }
    CHECK(w.data[2 * holds] == static_cast<float>(blocks) * kBlock + 1.0f);
    return 0;
}

// The next take of the track is mono, started over the running stereo one:
// each file has its own width and neither has the other's samples.
int test_a_mono_take_over_a_stereo_one() {
    Rig rig("over");
    Session& s = *rig.session;
    s.disk().start();
    std::string error;
    CHECK(s.start_recording(1, &error));
    for (int b = 0; b < 10; ++b) rig.block();
    s.tracks()[0]->set_inputs(1, Track::kNoInput, 1);
    CHECK(s.start_recording(2, &error));
    for (int b = 0; b < 10; ++b) rig.block();
    CHECK(s.stop(&error));
    auto files = rig.closed();
    CHECK(files.size() == 2);
    const Wave first = wave(files[{1, 0}]);
    CHECK(first.frames == 10 * kBlock && both_sides_from(first, 1.0f));
    const Wave second = wave(files[{2, 0}]);
    CHECK(second.channels == 1 && second.frames == 10 * kBlock && second.at == 10 * kBlock);
    CHECK(second.data.front() == -static_cast<float>(10 * kBlock + 1));
    return 0;
}

// The interface has no such input: silence on that side, the other kept.
int test_a_missing_side_is_silence() {
    Rig rig("missing");
    Session& s = *rig.session;
    s.tracks()[0]->set_inputs(0, 7, 2);
    s.disk().start();
    std::string error;
    CHECK(s.start_recording(1, &error));
    for (int b = 0; b < 5; ++b) rig.block();
    CHECK(s.stop(&error));
    auto files = rig.closed();
    const Wave w = wave(files[{1, 0}]);
    CHECK(w.channels == 2 && w.frames == 5 * kBlock);
    for (std::size_t f = 0; f < static_cast<std::size_t>(w.frames); ++f) {
        CHECK(w.data[2 * f] == static_cast<float>(f + 1) && w.data[2 * f + 1] == 0.0f);
    }
    return 0;
}

// A crash after a checkpoint: what the file holds past its header is found,
// in whole stereo frames.
int test_a_crashed_take_is_recovered() {
    Rig rig("recover");
    Session& s = *rig.session;
    std::string error;
    CHECK(s.start_recording(1, &error));
    for (int b = 0; b < 10; ++b) rig.block();
    s.disk().drain_once();
    s.disk().checkpoint_all();
    for (int b = 0; b < 10; ++b) rig.block();
    s.disk().drain_once();
    const std::string crashed = (rig.dir / "crashed.wav").string();
    fs::copy_file(s.tracks()[0]->writer().path(), crashed);
    CHECK(s.stop(&error));
    CHECK(sonora::recover_take(crashed).frames == 20 * kBlock);
    const Wave w = wave(crashed);
    CHECK(w.frames == 20 * kBlock && both_sides_from(w, 1.0f));
    return 0;
}

// Heard as it is recorded: the two sides apart, and metered by the louder.
int test_both_inputs_are_monitored() {
    Rig rig("monitor");
    Session& s = *rig.session;
    sonora::PlanSizes sizes;
    sizes.tracks = 1;
    sizes.nodes = 3;
    sizes.edges = 2;
    PlaybackPlan* p = sonora::create_plan(sizes);
    p->epoch = s.plans().next_epoch();
    p->chunk_frames = 256;
    p->pan_exponent = 0.5f;
    p->tracks[0].channels = 2;
    sonora::layout_monitor_graph(*p);
    CHECK(playback_test::publish_plan(s, p));
    Track& t = *s.tracks()[0];
    t.set_monitor(Track::Monitor::Input);
    playback_test::reset_heap_counts();
    for (int b = 0; b < 4; ++b) rig.block();
    CHECK(playback_test::heap_untouched());
    for (uint32_t i = 0; i < kBlock; ++i) {
        CHECK(rig.out_l[i] > 0.0f && rig.out_r[i] == -rig.out_l[i]);
    }
    // The right input alone moves the meter.
    t.set_inputs(7, 1, 2);
    t.take_peak();
    rig.block();
    CHECK(t.take_peak() == static_cast<float>(kBlock));
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    const struct {
        const char* name;
        int (*fn)();
    } tests[] = {
        {"both_inputs_reach_the_file", test_both_inputs_reach_the_file},
        {"a_punch_cuts_both_sides_at_the_frame", test_a_punch_cuts_both_sides_at_the_frame},
        {"loop_wraps_are_in_frames", test_loop_wraps_are_in_frames},
        {"an_overrun_keeps_the_sides_together", test_an_overrun_keeps_the_sides_together},
        {"a_mono_take_over_a_stereo_one", test_a_mono_take_over_a_stereo_one},
        {"a_missing_side_is_silence", test_a_missing_side_is_silence},
        {"a_crashed_take_is_recovered", test_a_crashed_take_is_recovered},
        {"both_inputs_are_monitored", test_both_inputs_are_monitored},
    };
    for (const auto& t : tests) {
        const int r = t.fn();
        std::printf("%s %s\n", r == 0 ? "PASS" : "FAIL", t.name);
        failed += r;
    }
    return failed == 0 ? 0 : 1;
}
