// SPDX-License-Identifier: GPL-3.0-or-later
//
// The click strip from the document (ADR-0355): the controller hands the
// click its fader and mute, and the plan builder routes it to the Master's
// outputs or to the device outputs settings.click names, and then only
// there. The gain and the route on the audio thread are engine/core's
// test_click_strip.
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "sonora/click.h"
#include "sonora/model/history.h"
#include "sonora/model/operations.h"
#include "sonora/playback_controller.h"
#include "sonora/session.h"

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

namespace fs = std::filesystem;
using namespace sonora::model;
using sonora::PlaybackController;
using sonora::Session;

constexpr uint32_t kBlock = 64;
constexpr uint32_t kOutputs = 4;

bool silent(const std::vector<float>& v) {
    for (float x : v) {
        if (x != 0.0f) return false;
    }
    return true;
}

// The first beat, at frame 0, through `ctl` showing `settings`; the four
// outputs into `out`.
int roll_first_block(const SessionSettings& settings, const char* name,
                     std::vector<float> (&out)[kOutputs], float& level) {
    const fs::path dir = fs::temp_directory_path() / name;
    fs::remove_all(dir);
    sonora::SessionConfig cfg;
    cfg.dir = dir.string();
    cfg.track_count = 1;
    cfg.playback.chunk_frames = 256;
    cfg.playback.window_seconds = 0.02;
    cfg.playback.pool_chunks = 64;
    cfg.playback.max_block_frames = 256;
    {
        Session s(cfg);
        s.create_dirs();
        History h(new_session(settings));
        PlaybackController ctl(s);
        std::string error;
        CHECK(ctl.show(h.current(), error));
        CHECK(ctl.settle(2.0));
        level = s.click().level();
        s.click().set_on(true);
        ctl.play();
        CHECK(ctl.settle(2.0));
        float* outs[kOutputs];
        for (uint32_t c = 0; c < kOutputs; ++c) {
            out[c].assign(kBlock, 0.0f);
            outs[c] = out[c].data();
        }
        sonora::backend::AudioBlock b{};
        b.outputs = outs;
        b.output_count = kOutputs;
        b.nframes = kBlock;
        s.process(b);
    }
    std::error_code ec;
    fs::remove_all(dir, ec);
    return 0;
}

int test_master_by_default() {
    std::vector<float> out[kOutputs];
    float level = 0.0f;
    CHECK(roll_first_block(SessionSettings{}, "sonora_test_click_strip_master", out, level) == 0);
    CHECK(level == 1.0f);
    CHECK(!silent(out[0]) && !silent(out[1]));
    CHECK(silent(out[2]) && silent(out[3]));
    return 0;
}

int test_hardware_route_and_level() {
    SessionSettings s;
    s.click.gain_db = -6.0f;
    s.click.hardware = 2;
    s.click.hardware_width = 2;
    std::vector<float> out[kOutputs];
    float level = 0.0f;
    CHECK(roll_first_block(s, "sonora_test_click_strip_hw", out, level) == 0);
    CHECK(std::fabs(level - std::pow(10.0f, -6.0f / 20.0f)) < 1e-6f);
    CHECK(silent(out[0]) && silent(out[1]));   // not on the Master as well
    CHECK(!silent(out[2]) && !silent(out[3]));
    return 0;
}

int test_mono_route_and_mute() {
    SessionSettings s;
    s.click.hardware = 3;
    s.click.hardware_width = 1;
    std::vector<float> out[kOutputs];
    float level = 0.0f;
    CHECK(roll_first_block(s, "sonora_test_click_strip_mono", out, level) == 0);
    CHECK(silent(out[0]) && silent(out[1]) && silent(out[2]));
    CHECK(!silent(out[3]));
    s.click.mute = true;
    CHECK(roll_first_block(s, "sonora_test_click_strip_muted", out, level) == 0);
    CHECK(level == 0.0f);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    const struct {
        const char* name;
        int (*fn)();
    } tests[] = {
        {"master_by_default", test_master_by_default},
        {"hardware_route_and_level", test_hardware_route_and_level},
        {"mono_route_and_mute", test_mono_route_and_mute},
    };
    for (const auto& t : tests) {
        const int r = t.fn();
        std::printf("%s %s\n", r == 0 ? "PASS" : "FAIL", t.name);
        failed += r;
    }
    return failed == 0 ? 0 : 1;
}
