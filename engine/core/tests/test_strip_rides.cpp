// SPDX-License-Identifier: GPL-3.0-or-later
//
// An aux return's and the Master's rides on the audio thread (ADR-0027
// §10): Read writes nothing; Touch writes while held, Latch from the touch
// until the roll stops, Write the whole pass; each write carries
// kWriteStripFlag, the engine strip and the strip key, the offset the lane
// held at the touch plus the fader's move; a full ring counts an overrun
// and never waits.
#include <atomic>
#include <cstdio>
#include <vector>

#include "sonora/automation_write.h"
#include "sonora/playback_plan.h"
#include "sonora/ringbuffer.h"
#include "sonora/strip_automation.h"

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

using namespace sonora;

constexpr uint32_t kBuses = 2;
constexpr uint64_t kBusKey = 77;

// Bus 0 with a flat -6 dB volume lane; the Master's row last.
PlaybackPlan* plan() {
    PlanSizes sizes;
    sizes.strips = kBuses + 1;
    sizes.auto_points = 1;
    PlaybackPlan* p = create_plan(sizes);
    p->epoch = 1;
    p->strips[0].key = kBusKey;
    p->strips[0].first[kStripVolume] = 0;
    p->strips[0].count[kStripVolume] = 1;
    p->auto_points[0] = PlanAutoPoint{0, -6.0f};
    p->strips[kBuses].key = 0;
    return p;
}

struct Rig {
    PlaybackPlan* p = plan();
    StripAutomation strips{kBuses, 0};
    RingBuffer<AutomationWrite> ring{1024};
    std::atomic<uint64_t> overruns{0};
    uint64_t at = 0;
    ~Rig() { destroy_plan(p); }

    // One callback of 64 frames with bus 0's fader at `fader`.
    void callback(bool rolling, float fader) {
        for (uint32_t s = 0; s < strips.strips(); ++s) strips.fader_db()[s] = 0.0f;
        strips.fader_db()[0] = fader;
        StripAutomation::Callback cb;
        cb.rolling = rolling;
        cb.start = static_cast<int64_t>(at);
        cb.frames = 64;
        cb.pass = 1;
        cb.epoch = 1;
        strips.begin(*p, cb, ring, overruns);
        if (rolling) at += 64;
    }

    std::vector<AutomationWrite> drain() {
        std::vector<AutomationWrite> out(ring.read_space());
        out.resize(ring.read(out.data(), out.size()));
        return out;
    }
};

int test_read_writes_nothing_and_plays_the_lane() {
    Rig r;
    r.callback(true, 0.0f);
    CHECK(r.drain().empty());
    CHECK(r.strips.volume_on(0) && !r.strips.volume_on(kBuses));
    // The fader plus the lane's offset.
    const float g = r.strips.volume_gain(*r.p, 0, 100);
    CHECK(g > 0.5011f && g < 0.5013f);
    return 0;
}

int test_touch_writes_while_held() {
    Rig r;
    r.strips.set_mode(0, StripAutomation::kTouch);
    r.callback(true, 0.0f);
    CHECK(r.drain().empty());
    r.strips.set_touched(0, true);
    r.callback(true, 0.0f);    // the touch: the lane's -6 is held
    r.callback(true, -3.0f);   // moved down 3 dB
    const std::vector<AutomationWrite> w = r.drain();
    CHECK(w.size() == 2);
    CHECK((w[0].param & kWriteStripFlag) != 0 && (w[0].param & 0x7F) == kStripVolume);
    CHECK(w[0].track == 0 && w[0].track_id == kBusKey && w[0].frames == 64);
    CHECK(w[0].value == -6.0f && w[1].value == -9.0f);
    r.strips.set_touched(0, false);
    r.callback(true, 0.0f);
    CHECK(r.drain().empty());
    return 0;
}

int test_latch_holds_until_stop_and_write_writes_the_pass() {
    Rig r;
    r.strips.set_mode(0, StripAutomation::kLatch);
    r.strips.set_touched(0, true);
    r.callback(true, 0.0f);
    r.strips.set_touched(0, false);
    r.callback(true, 0.0f);
    CHECK(r.drain().size() == 2);
    r.callback(false, 0.0f);   // stopped: the latch ends
    r.callback(true, 0.0f);
    CHECK(r.drain().empty());

    Rig w;
    w.strips.set_mode(kBuses, StripAutomation::kWrite);
    w.callback(true, 0.0f);
    w.callback(true, 0.0f);
    const std::vector<AutomationWrite> got = w.drain();
    CHECK(got.size() == 2);
    // The Master: its key is kMasterOutput, 0.
    CHECK(got[0].track == kBuses && got[0].track_id == 0 && got[0].value == 0.0f);
    // A trim mode is never set on a strip.
    w.strips.set_mode(0, 6);
    CHECK(w.strips.mode(0) == StripAutomation::kRead);
    return 0;
}

int test_a_full_ring_counts_an_overrun() {
    Rig r;
    RingBuffer<AutomationWrite> tiny(1);
    r.strips.set_mode(0, StripAutomation::kWrite);
    for (int i = 0; i < 4; ++i) {
        for (uint32_t s = 0; s < r.strips.strips(); ++s) r.strips.fader_db()[s] = 0.0f;
        StripAutomation::Callback cb;
        cb.rolling = true;
        cb.start = 64 * i;
        cb.frames = 64;
        r.strips.begin(*r.p, cb, tiny, r.overruns);
    }
    CHECK(r.overruns.load() >= 2);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_read_writes_nothing_and_plays_the_lane();
    failed += test_touch_writes_while_held();
    failed += test_latch_holds_until_stop_and_write_writes_the_pass();
    failed += test_a_full_ring_counts_an_overrun();
    if (failed != 0) {
        std::fprintf(stderr, "strip_rides: %d failed\n", failed);
        return 1;
    }
    std::printf("strip_rides: passed\n");
    return 0;
}
