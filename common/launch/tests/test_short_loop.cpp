// LaunchClock with a loop shorter than the block (ADR-0164, 2026-11-15
// amendment). The block splits at every wrap; only its first segment applies
// the queued commands, so a producer pushing while the callback walks the
// segments cannot overflow the merged transition list (4 x tracks).
#include "check.h"
#include "sonora/launch/launch_clock.h"
#include "sonora/launch/state_machine_launcher.h"

#include <vector>

using namespace sonora::launch;

namespace {

// The producer racing the audio thread: a scene launch lands in the queue
// before every segment the clock advances.
class RacingLauncher final : public Launcher {
public:
    explicit RacingLauncher(StateMachineLauncher& inner) : inner_(inner) {}

    bool assign_clip(std::uint32_t t, std::uint32_t s, ClipId c) override {
        return inner_.assign_clip(t, s, c);
    }
    bool set_quantize(Quantize q) override { return inner_.set_quantize(q); }
    bool trigger_cell(std::uint32_t t, std::uint32_t s) override { return inner_.trigger_cell(t, s); }
    bool trigger_scene(std::uint32_t s) override { return inner_.trigger_scene(s); }
    bool stop_track(std::uint32_t t) override { return inner_.stop_track(t); }
    bool stop_all() override { return inner_.stop_all(); }
    bool arm_record(std::uint32_t t, std::uint32_t s, ClipId c, std::uint32_t bars) override {
        return inner_.arm_record(t, s, c, bars);
    }
    std::uint64_t overruns() const override { return inner_.overruns(); }
    void set_transport(const TransportSnapshot& t) noexcept SONORA_RT override {
        inner_.set_transport(t);
    }
    TransitionList advance(std::int64_t start, std::uint32_t frames) noexcept SONORA_RT override {
        push();
        return inner_.advance(start, frames);
    }
    TransitionList advance_held(std::int64_t start,
                                std::uint32_t frames) noexcept SONORA_RT override {
        push();
        return inner_.advance_held(start, frames);
    }
    const LaunchGrid& grid() const override { return inner_.grid(); }

    std::uint32_t segments = 0;

private:
    void push() {
        inner_.trigger_scene(scene_);
        scene_ ^= 1u;
        ++segments;
    }
    StateMachineLauncher& inner_;
    std::uint32_t scene_ = 0;
};

LauncherConfig config(std::uint32_t tracks) {
    LauncherConfig c;
    c.tracks = tracks;
    c.scenes = 2;
    c.quantize = Quantize::Immediate;
    return c;
}

int test_commands_mid_block_wait_for_the_next() {
    StateMachineLauncher inner(config(4));
    RacingLauncher racing(inner);
    for (std::uint32_t t = 0; t < 4; ++t) {
        inner.assign_clip(t, 0, 10 + t);
        inner.assign_clip(t, 1, 20 + t);
    }
    LaunchClock clock(racing);
    BlockTransport tp;
    tp.rolling = true;
    tp.looping = true;
    tp.loop_start = 1000;
    tp.loop_end = 1100;  // 100 frames: a 512-frame block wraps five or six times
    tp.position = 1000;
    for (int block = 0; block < 10; ++block) {
        const std::uint32_t before = racing.segments;
        const TransitionList list = clock.process(tp, 512);
        CHECK(racing.segments - before >= 6);
        CHECK(list.dropped == 0);
        CHECK(list.count <= 4 * 4);
        if (block == 0) {
            CHECK(list.count == 4);  // the first launch: starts only
        } else {
            // The launches pushed during the last block, applied once here:
            // a stop and a start per track, on the block's first frame.
            CHECK(list.count == 8);
            for (std::uint32_t i = 0; i < list.count; ++i) CHECK(list[i].offset == 0);
        }
        tp.position = tp.loop_start + (tp.position + 512 - tp.loop_end) % 100;
    }
    CHECK(inner.overruns() == 0);
    return 0;
}

int test_fixed_capture_ends_in_the_same_block() {
    // 240 BPM 4/4 at 1 kHz: a 1000-frame bar, shorter than the block.
    StateMachineLauncher l(config(1));
    LaunchClock clock(l);
    BlockTransport tp;
    tp.rolling = true;
    tp.looping = true;
    tp.sample_rate = 1000.0;
    tp.tempo_bpm = 240.0;
    tp.loop_start = 0;
    tp.loop_end = 50;
    l.arm_record(0, 0, 77, 1);
    const TransitionList list = clock.process(tp, 4096);
    CHECK(list.dropped == 0);
    CHECK(list.count == 3);
    CHECK(list[0].kind == Transition::Kind::RecordStart);
    CHECK(list[0].offset == 0);
    CHECK(list[1].kind == Transition::Kind::RecordStop);
    CHECK(list[1].offset == 1000);
    CHECK(list[2].kind == Transition::Kind::Start);
    CHECK(list[2].clip == 77);
    CHECK(list[2].offset == 1000);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed |= test_commands_mid_block_wait_for_the_next();
    failed |= test_fixed_capture_ends_in_the_same_block();
    if (failed == 0) std::printf("launch_short_loop: ok\n");
    return failed;
}
