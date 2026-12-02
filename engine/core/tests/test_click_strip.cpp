// SPDX-License-Identifier: GPL-3.0-or-later
//
// The click strip on the audio thread (ADR-0355): the click at its fader's
// gain, silent when muted, ramped across one block to a new level, on the
// device outputs its route names and nowhere else, with no heap touched by
// process() while the level moves. The route from the document is
// engine/control's test_click_strip_plan.
#include <algorithm>
#include <cmath>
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
constexpr uint32_t kOutputs = 4;
constexpr uint32_t kQuarter = 960000;

struct Rig {
    fs::path dir;
    std::unique_ptr<Session> session;

    explicit Rig(const std::string& name) {
        dir = fs::temp_directory_path() / ("sonora_test_click_strip_" + name);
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

// 4/4 at 120 bpm from frame 0 at 48 kHz: a beat every 24000 frames.
ClickSegment four_four() {
    ClickSegment c;
    c.beat_ticks = kQuarter;
    c.num = 120;
    c.den = 3;
    c.beats = uint64_t{1} << 30;
    c.beats_per_bar = 4;
    return c;
}

bool publish(Session& s, uint32_t out0, uint32_t out1) {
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
    p->click[0] = four_four();
    p->click_out[0] = out0;
    p->click_out[1] = out1;
    return playback_test::publish_plan(s, p);
}

struct Outs {
    std::vector<float> ch[kOutputs];
};

void run(Session& s, Outs& o) {
    float* outs[kOutputs];
    for (uint32_t c = 0; c < kOutputs; ++c) {
        o.ch[c].assign(kBlock, 0.0f);
        outs[c] = o.ch[c].data();
    }
    const float* ins[1] = {nullptr};
    sonora::backend::AudioBlock b{};
    b.inputs = ins;
    b.input_count = 1;
    b.outputs = outs;
    b.output_count = kOutputs;
    b.nframes = kBlock;
    playback_test::t_counting = true;
    s.process(b);
    playback_test::t_counting = false;
}

bool silent(const std::vector<float>& v) {
    for (float x : v) {
        if (x != 0.0f) return false;
    }
    return true;
}

bool near(float a, float b) { return std::fabs(a - b) <= 1e-6f * std::max(1.0f, std::fabs(b)); }

// A stopped block lets the level ramp settle, then the downbeat at frame 0.
void settle_and_roll(Session& s, Outs& o) {
    s.transport().set_state(TransportState::Stopped);
    s.post_locate(0);
    run(s, o);
    s.play();
    run(s, o);
}

int test_level_scales_the_click() {
    Rig rig("level");
    Session& s = *rig.session;
    CHECK(publish(s, 0, 1));
    sonora::Click& c = s.click();
    c.set_on(true);
    c.set_level(-6.0f, false);
    const float g = std::pow(10.0f, -6.0f / 20.0f);
    CHECK(near(c.level(), g));
    Outs o;
    settle_and_roll(s, o);
    CHECK(near(o.ch[0][0], g * c.accent_peak()));
    CHECK(near(o.ch[1][0], g * c.accent_peak()));
    // 0 dB is the click every session had before the strip.
    c.set_level(0.0f, false);
    CHECK(c.level() == 1.0f);
    // Past +6 dB the fader stops at +6.
    c.set_level(12.0f, false);
    CHECK(near(c.level(), std::pow(10.0f, 6.0f / 20.0f)));
    return 0;
}

int test_mute_and_minus_inf_are_silent() {
    for (int pass = 0; pass < 2; ++pass) {
        Rig rig(pass == 0 ? "mute" : "inf");
        Session& s = *rig.session;
        CHECK(publish(s, 0, 1));
        sonora::Click& c = s.click();
        c.set_on(true);
        if (pass == 0) {
            c.set_level(0.0f, true);
        } else {
            c.set_level(sonora::Click::kSilentDb, false);
        }
        CHECK(c.level() == 0.0f);
        Outs o;
        settle_and_roll(s, o);
        for (uint64_t at = kBlock; at < 50000; at += kBlock) {
            CHECK(silent(o.ch[0]) && silent(o.ch[1]));
            run(s, o);
        }
    }
    return 0;
}

// A new level is reached across one block, never as a step: the block that
// changes it starts on the old gain.
int test_level_change_ramps() {
    Rig rig("ramp");
    Session& s = *rig.session;
    CHECK(publish(s, 0, 1));
    sonora::Click& c = s.click();
    c.set_on(true);
    Outs o;
    s.transport().set_state(TransportState::Stopped);
    s.post_locate(0);
    run(s, o);
    c.set_level(sonora::Click::kSilentDb, false);
    s.play();
    run(s, o);
    // The downbeat's first sample is at the old gain, 1, and the sound
    // fades to nothing by the block's end.
    CHECK(o.ch[0][0] == c.accent_peak());
    CHECK(std::fabs(o.ch[0][kBlock - 1]) < std::fabs(c.accent_peak()) / kBlock * 2.0f);
    run(s, o);
    CHECK(silent(o.ch[0]));
    return 0;
}

int test_hardware_route_plays_there_only() {
    {
        Rig rig("pair");
        Session& s = *rig.session;
        CHECK(publish(s, 2, 3));
        s.click().set_on(true);
        Outs o;
        settle_and_roll(s, o);
        CHECK(silent(o.ch[0]) && silent(o.ch[1]));   // not on the Master
        CHECK(o.ch[2][0] == s.click().accent_peak());
        CHECK(o.ch[3][0] == s.click().accent_peak());
    }
    {
        Rig rig("mono");
        Session& s = *rig.session;
        CHECK(publish(s, 3, 3));
        s.click().set_on(true);
        Outs o;
        settle_and_roll(s, o);
        CHECK(silent(o.ch[0]) && silent(o.ch[1]) && silent(o.ch[2]));
        // Once, not twice: a mono route is one output.
        CHECK(o.ch[3][0] == s.click().accent_peak());
    }
    {
        // A route past the device's outputs plays nowhere, never elsewhere.
        Rig rig("past");
        Session& s = *rig.session;
        CHECK(publish(s, 6, 7));
        s.click().set_on(true);
        Outs o;
        settle_and_roll(s, o);
        for (uint32_t ch = 0; ch < kOutputs; ++ch) CHECK(silent(o.ch[ch]));
    }
    return 0;
}

int test_level_moves_touch_no_heap() {
    Rig rig("heap");
    Session& s = *rig.session;
    CHECK(publish(s, 0, 1));
    s.click().set_on(true);
    Outs o;
    for (uint32_t c = 0; c < kOutputs; ++c) o.ch[c].assign(kBlock, 0.0f);
    s.play();
    run(s, o);
    reset_heap_counts();
    for (int i = 0; i < 2000; ++i) {
        // The control thread's store, interleaved with the callback.
        s.click().set_level(static_cast<float>(-(i % 40)), (i % 7) == 0);
        run(s, o);
    }
    CHECK(heap_untouched());
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    const struct {
        const char* name;
        int (*fn)();
    } tests[] = {
        {"level_scales_the_click", test_level_scales_the_click},
        {"mute_and_minus_inf_are_silent", test_mute_and_minus_inf_are_silent},
        {"level_change_ramps", test_level_change_ramps},
        {"hardware_route_plays_there_only", test_hardware_route_plays_there_only},
        {"level_moves_touch_no_heap", test_level_moves_touch_no_heap},
    };
    for (const auto& t : tests) {
        const int r = t.fn();
        std::printf("%s %s\n", r == 0 ? "PASS" : "FAIL", t.name);
        failed += r;
    }
    return failed == 0 ? 0 : 1;
}
