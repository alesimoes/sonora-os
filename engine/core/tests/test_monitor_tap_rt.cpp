// SPDX-License-Identifier: GPL-3.0-or-later
//
// The loudness monitor tap on the audio thread (ADR-0354 §1, §4): off by
// default and then it writes nothing; on a track or the Master it measures
// and writes every Nth post-fader pair; a switch mid-stream moves the
// generation and the new source's first pair; a track the control thread
// switched off stops at the next callback. process() touches no heap with
// the tap off or on, and under RTSan (CI's rtsan job, SONORA_RT on
// Session::process) any lock or allocation in the tap aborts this test.
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#define PLAYBACK_TEST_COUNT_HEAP 1
#include "playback_test.h"
#include "sonora/monitor_tap.h"
#include "sonora/session.h"

namespace {

namespace fs = std::filesystem;
using playback_test::heap_untouched;
using playback_test::reset_heap_counts;
using sonora::MonitorTap;
using sonora::Session;
using sonora::TapSource;

constexpr uint32_t kBlock = 64;

struct Rig {
    fs::path dir;
    std::unique_ptr<Session> session;
    std::vector<float> in;
    std::vector<float> l, r;
    uint64_t frame = 0;

    explicit Rig(const std::string& name) {
        dir = fs::temp_directory_path() / ("sonora_test_monitor_tap_" + name);
        fs::remove_all(dir);
        sonora::SessionConfig cfg;
        cfg.dir = dir.string();
        cfg.track_count = 2;
        cfg.format = sonora::WavWriter::Format::Float32;
        cfg.ring_seconds = 1.0;
        cfg.playback.chunk_frames = 256;
        cfg.playback.window_seconds = 0.02;
        cfg.playback.pool_chunks = 64;
        cfg.playback.max_block_frames = 256;
        session = std::make_unique<Session>(cfg);
        session->create_dirs();
        // Track 0 hears its input, so the tap has a signal after the fader.
        session->tracks()[0]->set_monitor(sonora::Track::Monitor::Input);
        session->tracks()[1]->set_monitor(sonora::Track::Monitor::Off);
        in.assign(kBlock, 0.0f);
        l.assign(kBlock, 0.0f);
        r.assign(kBlock, 0.0f);
    }
    ~Rig() {
        session.reset();
        std::error_code ec;
        fs::remove_all(dir, ec);
    }

    bool publish() {
        sonora::PlaybackPlan* p = playback_test::make_plan(session->plans().next_epoch(), 2, {},
                                                           256);
        return playback_test::publish_plan(*session, p);
    }

    // One callback with the heap counted: a 1 kHz sine on input 0.
    void block() {
        for (uint32_t i = 0; i < kBlock; ++i) {
            in[i] = 0.5f * static_cast<float>(std::sin(2.0 * 3.14159265358979 * 1000.0 *
                                                       static_cast<double>(frame + i) / 48000.0));
        }
        frame += kBlock;
        float* outs[2] = {l.data(), r.data()};
        const float* ins[2] = {in.data(), nullptr};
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
};

int test_off_by_default_writes_nothing() {
    Rig rig("off");
    CHECK(rig.publish());
    MonitorTap& tap = rig.session->monitor_tap();
    CHECK(tap.selected_kind() == TapSource::Off);
    reset_heap_counts();
    for (int i = 0; i < 50; ++i) rig.block();
    CHECK(heap_untouched());
    CHECK(tap.pairs_written() == 0);
    CHECK(tap.generation() == 0);
    return 0;
}

int test_track_then_master_then_off() {
    Rig rig("switch");
    CHECK(rig.publish());
    MonitorTap& tap = rig.session->monitor_tap();
    CHECK(tap.decimation() == 4);   // 48 kHz -> 12 kHz
    for (int i = 0; i < 4; ++i) rig.block();
    reset_heap_counts();

    tap.select(TapSource::Track, 0);
    const int blocks = 40;
    for (int i = 0; i < blocks; ++i) rig.block();
    CHECK(tap.active_kind() == TapSource::Track && tap.active_index() == 0);
    const uint32_t gen_track = tap.generation();
    CHECK(gen_track != 0);
    // One pair in four of the post-fader stream (TrackOut runs once a callback).
    CHECK(tap.pairs_written() == uint64_t{blocks} * kBlock / 4);
    std::vector<float> got(2 * 64);
    uint64_t first = 0;
    const std::size_t n = tap.copy_pairs(tap.source_start(), got.data(), 64, &first);
    CHECK(n == 64);
    float loudest = 0.0f;
    for (std::size_t k = 0; k < 2 * n; ++k) loudest = std::fmax(loudest, std::fabs(got[k]));
    CHECK(loudest > 0.05f);
    CHECK(tap.meter().true_peak_max_dbtp() > -40.0f);

    const uint64_t before = tap.pairs_written();
    tap.select(TapSource::Master, 0);
    rig.block();
    CHECK(tap.generation() != gen_track);
    CHECK(tap.active_kind() == TapSource::Master);
    CHECK(tap.source_start() == before);
    CHECK(tap.pairs_written() == before + kBlock / 4);

    // A track with nothing on it is still a source: it writes its silence.
    tap.select(TapSource::Track, 1);
    rig.block();
    CHECK(tap.active_kind() == TapSource::Track && tap.active_index() == 1);

    // A strip removed: the control thread turns the tap off before the
    // strip goes; from the next callback nothing is written.
    tap.select(TapSource::Off, 0);
    rig.block();
    const uint64_t stopped = tap.pairs_written();
    for (int i = 0; i < 20; ++i) rig.block();
    CHECK(tap.pairs_written() == stopped);
    CHECK(tap.active_kind() == TapSource::Off);
    CHECK(heap_untouched());
    return 0;
}

int test_reset_moves_generation_and_keeps_source() {
    Rig rig("reset");
    CHECK(rig.publish());
    MonitorTap& tap = rig.session->monitor_tap();
    tap.select(TapSource::Master, 0);
    for (int i = 0; i < 10; ++i) rig.block();
    const uint32_t gen = tap.generation();
    reset_heap_counts();
    tap.request_reset();
    rig.block();
    CHECK(heap_untouched());
    CHECK(tap.generation() != gen);
    CHECK(tap.active_kind() == TapSource::Master);
    return 0;
}

// A selection out of the session's range is refused on the control thread,
// so the audio thread never compares against a strip that cannot exist.
int test_out_of_range_is_refused() {
    Rig rig("range");
    MonitorTap& tap = rig.session->monitor_tap();
    CHECK(!tap.select_checked(TapSource::Track, 2, 2, 0));
    CHECK(!tap.select_checked(TapSource::Bus, 0, 2, 0));
    CHECK(tap.select_checked(TapSource::Track, 1, 2, 0));
    CHECK(tap.selected_kind() == TapSource::Track && tap.selected_index() == 1);
    return 0;
}

}  // namespace

int main() {
    int failures = 0;
    failures += test_off_by_default_writes_nothing();
    failures += test_track_then_master_then_off();
    failures += test_reset_moves_generation_and_keeps_source();
    failures += test_out_of_range_is_refused();
    if (failures != 0) {
        std::fprintf(stderr, "%d test(s) failed\n", failures);
        return 1;
    }
    std::puts("monitor tap rt: ok");
    return 0;
}
