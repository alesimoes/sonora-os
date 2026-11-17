// SPDX-License-Identifier: GPL-3.0-or-later
//
// The loop preview's voice (ADR-0260 §4, §5): a loaded slot plays at its
// gain after a ramp in and ends Finished; a stop ramps out and ends
// Stopped; a second start replaces the first; two busy slots refuse a
// third; and through Session::process() it reaches the monitor outputs,
// touches no heap, and ends Recording in the period a take starts.
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#define PLAYBACK_TEST_COUNT_HEAP 1
#include "playback_test.h"
#include "sonora/loop_preview_voice.h"
#include "sonora/session.h"

namespace {

namespace fs = std::filesystem;
using sonora::LoopPreviewVoice;

constexpr uint32_t kBlock = 64;
constexpr uint32_t kRamp = LoopPreviewVoice::kRampFrames;

bool near(float a, float b) { return std::fabs(a - b) < 1e-5f; }

// One block straight into the voice; outputs start at zero.
void render(LoopPreviewVoice& v, std::vector<float>& l, std::vector<float>& r, bool take = false,
            uint32_t frames = kBlock) {
    l.assign(frames, 0.0f);
    r.assign(frames, 0.0f);
    float* outs[2] = {l.data(), r.data()};
    sonora::backend::AudioBlock b{};
    b.outputs = outs;
    b.output_count = 2;
    b.nframes = frames;
    v.render(b, 0, 1, take);
}

// Claims a slot and fills it: left 1.0, right -0.5, `frames` long.
int load(LoopPreviewVoice& v, std::size_t frames) {
    const int s = v.claim();
    if (s == LoopPreviewVoice::kNoSlot) return s;
    for (std::size_t i = 0; i < frames; ++i) {
        v.channel(s, 0)[i] = 1.0f;
        v.channel(s, 1)[i] = -0.5f;
    }
    return s;
}

int test_plays_ramps_in_and_finishes() {
    LoopPreviewVoice v(1000);
    const int s = load(v, 3 * kBlock);
    CHECK(s != LoopPreviewVoice::kNoSlot);
    CHECK(v.play(s, 3 * kBlock, 0.5f, 7));
    std::vector<float> l, r;
    render(v, l, r);
    CHECK(near(l[0], 0.5f / kRamp));
    CHECK(near(l[kRamp - 1], 0.5f));
    CHECK(near(r[kRamp - 1], -0.25f));
    LoopPreviewVoice::Ended e{};
    CHECK(!v.next_ended(e));
    render(v, l, r);
    CHECK(near(l[10], 0.5f));
    render(v, l, r);
    CHECK(near(l[kBlock - 1], 0.5f));
    CHECK(v.next_ended(e));
    CHECK(e.id == 7 && e.why == LoopPreviewVoice::kFinished);
    render(v, l, r);
    CHECK(l[0] == 0.0f);
    // Both slots are Free again.
    const int a = v.claim();
    const int b = v.claim();
    CHECK(a != LoopPreviewVoice::kNoSlot && b != LoopPreviewVoice::kNoSlot && a != b);
    return 0;
}

int test_stop_ramps_out() {
    LoopPreviewVoice v(1000);
    const int s = load(v, 1000);
    CHECK(v.play(s, 1000, 1.0f, 1));
    std::vector<float> l, r;
    render(v, l, r);
    render(v, l, r);
    CHECK(near(l[0], 1.0f));
    CHECK(v.stop(LoopPreviewVoice::kStopped));
    render(v, l, r);
    LoopPreviewVoice::Ended e{};
    CHECK(v.next_ended(e));
    CHECK(e.id == 1 && e.why == LoopPreviewVoice::kStopped);
    CHECK(l[0] < 1.0f && l[0] > 0.9f);
    CHECK(l[kRamp - 1] == 0.0f);
    render(v, l, r);
    CHECK(l[0] == 0.0f);
    // A stop with nothing playing says nothing.
    CHECK(v.stop(LoopPreviewVoice::kStopped));
    render(v, l, r);
    CHECK(!v.next_ended(e));
    return 0;
}

int test_replace_and_busy_slots() {
    LoopPreviewVoice v(1000);
    const int a = load(v, 1000);
    CHECK(v.play(a, 1000, 1.0f, 1));
    std::vector<float> l, r;
    render(v, l, r);
    const int b = load(v, 1000);
    CHECK(b != LoopPreviewVoice::kNoSlot && b != a);
    CHECK(v.play(b, 1000, 1.0f, 2));
    // One sounds, one waits: no third.
    CHECK(v.claim() == LoopPreviewVoice::kNoSlot);
    render(v, l, r);
    LoopPreviewVoice::Ended e{};
    CHECK(v.next_ended(e));
    CHECK(e.id == 1 && e.why == LoopPreviewVoice::kReplaced);
    CHECK(!v.next_ended(e));
    // The fading one and the new one overlap for one ramp: no gap, no jump.
    CHECK(near(l[0], 1.0f - 1.0f / kRamp + 1.0f / kRamp));
    render(v, l, r);
    CHECK(near(l[0], 1.0f));
    // The first slot came back once its fade ended.
    const int c = v.claim();
    CHECK(c == a);
    v.release(c);
    return 0;
}

int test_take_ends_it() {
    LoopPreviewVoice v(1000);
    const int s = load(v, 1000);
    CHECK(v.play(s, 1000, 1.0f, 3));
    std::vector<float> l, r;
    // A take that starts in the same period it would have begun.
    render(v, l, r, true);
    LoopPreviewVoice::Ended e{};
    CHECK(v.next_ended(e));
    CHECK(e.id == 3 && e.why == LoopPreviewVoice::kRecording);
    render(v, l, r, true);
    CHECK(l[0] == 0.0f && r[0] == 0.0f);
    return 0;
}

struct Rig {
    fs::path dir;
    std::unique_ptr<sonora::Session> session;

    Rig() {
        dir = fs::temp_directory_path() / "sonora_test_loop_preview_voice";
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
        session = std::make_unique<sonora::Session>(cfg);
        session->create_dirs();
        session->tracks()[0]->set_monitor(sonora::Track::Monitor::Off);
    }
    ~Rig() {
        session.reset();
        std::error_code ec;
        fs::remove_all(dir, ec);
    }
};

bool publish(sonora::Session& s) {
    sonora::PlanSizes sizes;
    sizes.tracks = 1;
    sizes.nodes = 3;
    sizes.edges = 2;
    sonora::PlaybackPlan* p = sonora::create_plan(sizes);
    p->epoch = s.plans().next_epoch();
    p->chunk_frames = 256;
    p->pan_exponent = 0.5f;
    p->tracks[0].channels = 1;
    sonora::layout_monitor_graph(*p);
    return playback_test::publish_plan(s, p);
}

void process(sonora::Session& s, std::vector<float>& l, std::vector<float>& r) {
    l.assign(kBlock, -1.0f);
    r.assign(kBlock, -1.0f);
    float* outs[2] = {l.data(), r.data()};
    const float* ins[1] = {nullptr};
    sonora::backend::AudioBlock b{};
    b.inputs = ins;
    b.input_count = 1;
    b.outputs = outs;
    b.output_count = 2;
    b.nframes = kBlock;
    playback_test::t_counting = true;
    s.process(b);
    playback_test::t_counting = false;
}

int test_through_session() {
    Rig rig;
    sonora::Session& s = *rig.session;
    CHECK(publish(s));
    LoopPreviewVoice v(48000);
    s.set_loop_preview(&v);
    std::vector<float> l, r;
    process(s, l, r);
    CHECK(l[0] == 0.0f);

    const int slot = load(v, 48000);
    CHECK(v.play(slot, 48000, 1.0f, 9));
    playback_test::reset_heap_counts();
    for (int i = 0; i < 4; ++i) process(s, l, r);
    CHECK(playback_test::heap_untouched());
    CHECK(near(l[0], 1.0f) && near(r[0], -0.5f));

    s.tracks()[0]->set_rec_armed(true);
    s.disk().start();
    std::string error;
    CHECK(s.start_recording(1, &error));
    process(s, l, r);
    LoopPreviewVoice::Ended e{};
    CHECK(v.next_ended(e));
    CHECK(e.id == 9 && e.why == LoopPreviewVoice::kRecording);
    process(s, l, r);
    CHECK(l[0] == 0.0f && r[0] == 0.0f);
    CHECK(playback_test::heap_untouched());
    s.set_loop_preview(nullptr);
    s.stop();
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_plays_ramps_in_and_finishes();
    failed += test_stop_ramps_out();
    failed += test_replace_and_busy_slots();
    failed += test_take_ends_it();
    failed += test_through_session();
    if (failed == 0) std::printf("loop_preview_voice: ok\n");
    return failed == 0 ? 0 : 1;
}
