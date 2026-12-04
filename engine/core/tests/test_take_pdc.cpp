// SPDX-License-Identifier: GPL-3.0-or-later
//
// Takes under plug-in delay compensation (ADR-0019, update 2026-12-03): the
// performer plays to the mix, heard the plan's compensation after the
// playhead, so a take is placed by L plus that compensation, latched when
// it starts. The capture, ClosedTake::latency and a loop take's figure all
// carry that one total; with no compensation a take lands as it did.
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "playback_test.h"
#include "sonora/session.h"
#include "sonora/wav_reader.h"

namespace {

namespace fs = std::filesystem;
using sonora::PlaybackPlan;
using sonora::Session;

constexpr uint32_t kBlock = 64;
constexpr uint32_t kL = 300;

struct Rig {
    fs::path dir;
    std::unique_ptr<Session> session;
    uint64_t heard = 0;   // frames of input fed so far

    explicit Rig(const std::string& name) {
        dir = fs::temp_directory_path() / ("sonora_test_take_pdc_" + name);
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

    // Each input frame says which playhead frame it arrived at, plus one.
    void block() {
        std::vector<float> in(kBlock), l(kBlock), r(kBlock);
        const uint64_t at = session->transport().playhead();
        for (uint32_t i = 0; i < kBlock; ++i) in[i] = static_cast<float>(at + i + 1);
        float* outs[2] = {l.data(), r.data()};
        const float* ins[1] = {in.data()};
        sonora::backend::AudioBlock b{};
        b.inputs = ins;
        b.input_count = 1;
        b.outputs = outs;
        b.output_count = 2;
        b.nframes = kBlock;
        session->process(b);
    }
};

bool publish(Session& s, uint32_t compensation) {
    sonora::PlanSizes sizes;
    sizes.tracks = 1;
    sizes.nodes = 3;
    sizes.edges = 2;
    PlaybackPlan* p = sonora::create_plan(sizes);
    p->epoch = s.plans().next_epoch();
    p->chunk_frames = 256;
    p->pan_exponent = 0.5f;
    p->tracks[0].channels = 1;
    sonora::layout_monitor_graph(*p);
    p->compensation_frames = compensation;
    return playback_test::publish_plan(s, p);
}

// A take from 0 with L = kL under `compensation`: its file starts at
// timeline 0 with the input that arrived kL + compensation later, and the
// closed take says that total.
int plain_take(uint32_t compensation) {
    Rig rig("plain_" + std::to_string(compensation));
    Session& s = *rig.session;
    CHECK(publish(s, compensation));
    CHECK(s.set_input_latency(kL));
    s.tracks()[0]->set_rec_armed(true);
    s.disk().start();
    std::string error;
    CHECK(s.start_recording(1, &error));
    // A plan published mid-take does not move it: the figure is latched.
    for (int b = 0; b < 40; ++b) {
        rig.block();
        if (b == 5) CHECK(publish(s, compensation + 5000));
    }
    CHECK(s.take_origin() == 0);
    CHECK(s.stop(&error));
    const std::vector<Session::ClosedTake> closed = s.closed_takes();
    CHECK(closed.size() == 1);
    CHECK(closed[0].latency == kL + compensation);
    CHECK(closed[0].origin == 0);

    sonora::WavReader w;
    CHECK(w.open(s.tracks()[0]->writer().path(), error));
    CHECK(w.time_reference() == 0);
    CHECK(w.frames() == 40 * kBlock - kL - compensation);
    std::vector<float> take(static_cast<std::size_t>(w.frames()));
    CHECK(w.read(0, w.frames(), take.data()) == w.frames());
    for (std::size_t f = 0; f < take.size(); ++f) {
        if (take[f] != static_cast<float>(f + kL + compensation + 1)) {
            std::fprintf(stderr, "  frame %zu holds %g\n", f, take[f]);
            CHECK(false);
        }
    }
    return 0;
}

int test_take_compensates_l_and_pdc() {
    CHECK(plain_take(1000) == 0);
    return 0;
}

int test_no_compensation_keeps_the_old_placement() {
    CHECK(plain_take(0) == 0);
    return 0;
}

// A punch: its capture range runs L + compensation later on the playhead.
int test_punch_compensates_l_and_pdc() {
    Rig rig("punch");
    Session& s = *rig.session;
    CHECK(publish(s, 700));
    CHECK(s.set_input_latency(kL));
    s.tracks()[0]->set_rec_armed(true);
    s.disk().start();
    sonora::PunchRange range;
    range.monitor_in = 640;
    range.monitor_out = 1280;
    range.capture_from = 640;
    range.capture_to = 1280;
    std::string error;
    CHECK(s.start_punch(1, range, &error));
    for (int b = 0; b < 60; ++b) rig.block();
    CHECK(s.stop(&error));
    const std::vector<Session::ClosedTake> closed = s.closed_takes();
    CHECK(closed.size() == 1 && closed[0].latency == kL + 700 && closed[0].origin == 640);
    sonora::WavReader w;
    CHECK(w.open(s.tracks()[0]->writer().path(), error));
    CHECK(w.time_reference() == 640);
    CHECK(w.frames() == 640);
    std::vector<float> take(640);
    CHECK(w.read(0, 640, take.data()) == 640);
    CHECK(take.front() == static_cast<float>(640 + kL + 700 + 1));
    CHECK(take.back() == static_cast<float>(1279 + kL + 700 + 1));
    return 0;
}

// A loop take carries the total in its range, which its wraps and its
// closing count with.
int test_loop_take_compensates_l_and_pdc() {
    Rig rig("loop");
    Session& s = *rig.session;
    CHECK(publish(s, 900));
    sonora::LoopRange loop;
    loop.from = 1024;
    loop.to = 1024 + 2048;
    loop.start = 0;
    loop.latency = kL;
    s.tracks()[0]->set_rec_armed(true);
    s.disk().start();
    std::string error;
    CHECK(s.start_loop(1, loop, &error));
    for (int b = 0; b < 100; ++b) rig.block();
    CHECK(s.stop(&error));
    const std::vector<Session::ClosedTake> closed = s.closed_takes();
    CHECK(closed.size() == 1 && closed[0].looped);
    CHECK(closed[0].loop.latency == kL + 900);
    CHECK(closed[0].latency == kL + 900);
    CHECK(closed[0].loop_wraps >= 2);
    CHECK(closed[0].files.size() == 1);
    const auto& wraps = closed[0].files[0].wraps;
    CHECK(wraps.size() >= 2);
    // The first wrap at B = 3072 playhead frames from the start at 0: the
    // sample lining up with A arrives L + compensation after it.
    CHECK(wraps[0] == 3072 + kL + 900);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    const struct {
        const char* name;
        int (*fn)();
    } tests[] = {
        {"take_compensates_l_and_pdc", test_take_compensates_l_and_pdc},
        {"no_compensation_keeps_the_old_placement", test_no_compensation_keeps_the_old_placement},
        {"punch_compensates_l_and_pdc", test_punch_compensates_l_and_pdc},
        {"loop_take_compensates_l_and_pdc", test_loop_take_compensates_l_and_pdc},
    };
    for (const auto& t : tests) {
        const int r = t.fn();
        std::printf("%s %s\n", r == 0 ? "PASS" : "FAIL", t.name);
        failed += r;
    }
    return failed == 0 ? 0 : 1;
}
