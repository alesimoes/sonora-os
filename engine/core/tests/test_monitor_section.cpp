// SPDX-License-Identifier: GPL-3.0-or-later
//
// The monitor section (ADR-0394): dim, mute and mono on the monitor outputs
// only, ramped, bit-exact when off, and never in what a bounce takes.
#include <cstdio>
#include <vector>

#define PLAYBACK_TEST_COUNT_HEAP 1
#include "routing_rig.h"
#include "sonora/master_tap.h"

namespace {

using namespace routing_rig;
using playback_test::heap_untouched;
using playback_test::reset_heap_counts;

int on_its_own() {
    sonora::MonitorSection m;
    std::vector<float> l(64, 1.0f);
    std::vector<float> r(64, 0.5f);
    const auto fill = [&]() {
        l.assign(64, 1.0f);
        r.assign(64, 0.5f);
    };
    m.process(l.data(), r.data(), 64);
    CHECK(l[0] == 1.0f && r[63] == 0.5f);
    m.set_dim(true);
    m.process(l.data(), r.data(), 64);
    CHECK(l[0] > 0.9f && std::fabs(l[63] - 0.1f) < 1e-6f);   // a ramp, not a step
    fill();
    m.process(l.data(), r.data(), 64);
    CHECK(std::fabs(l[0] - 0.1f) < 1e-6f && std::fabs(r[0] - 0.05f) < 1e-6f);
    // Mute wins over dim.
    m.set_mute(true);
    m.process(l.data(), r.data(), 64);
    fill();
    m.process(l.data(), r.data(), 64);
    CHECK(l[0] == 0.0f && r[63] == 0.0f);
    m.set_mute(false);
    m.set_dim(false);
    m.set_mono(true);
    m.process(l.data(), r.data(), 64);
    fill();
    m.process(l.data(), r.data(), 64);
    CHECK(l[0] == 0.75f && r[0] == 0.75f);
    // One output, or none.
    m.set_dim(true);
    fill();
    m.process(l.data(), nullptr, 64);
    CHECK(std::fabs(l[63] - 0.1f) < 1e-6f);
    m.process(nullptr, nullptr, 64);
    return 0;
}

int after_the_bounce() {
    Rig rig(1);
    Session& s = *rig.session;
    DelayLinePool pool(s.delay_lines());
    CHECK(rig.publish(rig.plan({}, {}, 0, {}, pool)));
    settle(rig);
    sonora::MasterTap tap(4096);
    tap.start_at(0);
    s.set_master_tap(&tap);
    s.transport().set_state(sonora::TransportState::Rolling);
    s.monitor_section().set_mute(true);
    reset_heap_counts();
    rig.block();
    const int64_t at = rig.frame;
    rig.block();
    CHECK(heap_untouched());
    CHECK(rig.out[0][0] == 0.0f && rig.out[1][kBlock - 1] == 0.0f);
    float taken[4 * kBlock];
    CHECK(tap.read(taken, 2 * kBlock) == 2 * kBlock);
    for (uint32_t i = 0; i < kBlock; ++i) {
        CHECK(taken[2 * (kBlock + i)] == signal(at + i));
    }
    s.set_master_tap(nullptr);
    return 0;
}

}  // namespace

int main() {
    int failed = on_its_own();
    failed += after_the_bounce();
    std::printf("monitor_section: %s\n", failed == 0 ? "ok" : "FAILED");
    return failed == 0 ? 0 : 1;
}
