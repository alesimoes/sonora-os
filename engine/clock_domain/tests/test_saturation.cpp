// SPDX-License-Identifier: GPL-3.0-or-later
// The clock domain at its edges (ADR-0289 §2; RT audit): a follower
// unplugged mid-run goes silent and quiet, without allocating, and the
// refusal names it; a full marker queue or event ring counts what it lost;
// the shared clock toggled under drift lands back in lock; a device whose
// counter starts near 2^40 locks as one that starts at 0.
#include <cmath>

#include "scripted.h"

namespace {

void unplugged_mid_run() {
    constexpr uint32_t kPeriod = 256;
    rig::Options o;
    o.drift_ppb = 200 * 1000;
    o.unplug_at = 3000 * kPeriod;
    o.capture_frames = 7000 * kPeriod;
    auto r = std::make_unique<rig::Rig>(o);
    CHECK(r->step_until_locked(5000) <= 5000);
    uint32_t steps = 0;
    while (r->follower().lock_state() != cd::LockState::Gone && steps < 5000) {
        r->set.step();
        ++steps;
    }
    CHECK(r->follower().lock_state() == cd::LockState::Gone);
    cd::Discontinuity d{};
    while (r->follower().pop_marker(d)) {
    }
    const uint64_t before = rig::allocations.load();
    for (int k = 0; k < 500; ++k) r->set.step();
    CHECK(rig::allocations.load() == before);
    CHECK(!r->follower().pop_marker(d));
    const float* in = r->domain.input(0, 0);
    std::size_t loud = 0;
    for (uint32_t f = 0; f < kPeriod; ++f) loud += in[f] != 0.0f;
    CHECK(loud == 0);
    const std::string why = r->domain.arm_refusal();
    std::printf("unplugged: %s\n", why.c_str());
    CHECK(why.find("follower interface 1") != std::string::npos);
    CHECK(why.find("gone") != std::string::npos);
}

void marker_queue_full_is_counted() {
    rig::Options o;
    auto r = std::make_unique<rig::Rig>(o);
    for (int k = 0; k < 20; ++k) r->set.step();
    constexpr int kHoles = 200;
    for (int k = 0; k < kHoles; ++k) {
        r->set.inject_xrun(1);
        r->set.step();
    }
    int popped = 0;
    cd::Discontinuity d{};
    while (r->follower().pop_marker(d)) ++popped;
    std::printf("markers: %d kept, %u lost\n", popped, r->follower().lost_markers());
    CHECK(popped > 0);
    CHECK(r->follower().lost_markers() > 0);
    // Two xruns may land in one follower period and make one hole.
    CHECK(popped + static_cast<int>(r->follower().lost_markers()) >= kHoles / 2);
}

void event_ring_full_is_counted() {
    constexpr uint32_t kPeriod = 64;
    cd::FollowerRing ring(1, kPeriod, 4);
    std::vector<float> buf(kPeriod, 0.5f);
    const float* ptr[1] = {buf.data()};
    sonora::backend::AudioBlock b{};
    b.inputs = ptr;
    b.input_count = 1;
    b.nframes = kPeriod;
    // A hole before every period, the reader never draining.
    constexpr int kHoles = 200;
    for (int k = 0; k < kHoles; ++k) {
        b.frame_time = static_cast<uint64_t>(k) * 2 * kPeriod;
        ring.transfer(b);
    }
    int popped = 0;
    cd::RingEvent e{};
    while (ring.pop_event(e)) ++popped;
    std::printf("events: %d kept, %u lost\n", popped, ring.lost_events());
    CHECK(popped > 0);
    CHECK(ring.lost_events() > 0);
}

void shared_clock_toggled_under_drift() {
    constexpr int64_t kPpb = 300 * 1000;
    rig::Options o;
    o.drift_ppb = kPpb;
    auto r = std::make_unique<rig::Rig>(o);
    for (int round = 0; round < 10; ++round) {
        const bool shared = round % 2 == 0;
        r->domain.set_shared_clock(0, shared);
        for (int k = 0; k < 300; ++k) {
            r->set.step();
            const cd::LockState s = r->follower().lock_state();
            CHECK(shared ? s == cd::LockState::Pinned : s != cd::LockState::Pinned);
            if (shared) CHECK(r->follower().ratio() == 1.0);
            CHECK(std::fabs(r->follower().ratio() - 1.0) <= 1100e-6 + 1e-12);
        }
    }
    r->domain.set_shared_clock(0, false);
    const uint32_t locked = r->step_until_locked(5000);
    std::printf("toggled: locked %u periods after the last release\n", locked);
    CHECK(locked <= 5000);
    CHECK(std::fabs((r->follower().ratio() - 1.0) * 1e9 - kPpb) < 50e3);
}

void counters_near_2_to_the_40() {
    constexpr int64_t kPpb = 200 * 1000;
    scripted::Options o;
    o.drift_ppb = kPpb;
    o.origin = (uint64_t{1} << 40) - 12345;
    auto r = std::make_unique<scripted::Rig>(o);
    const uint32_t locked = r->step_until_locked(5000);
    std::printf("near 2^40: locked after %u periods, error %.3f frames\n", locked,
                r->follower().fill_error());
    CHECK(locked <= 5000);
    CHECK(std::fabs((r->follower().ratio() - 1.0) * 1e9 - kPpb) < 50e3);
    CHECK(std::fabs(r->follower().fill_error()) < 1.0);
    CHECK(r->follower().underruns() == 0);
}

}  // namespace

int main() {
    unplugged_mid_run();
    marker_queue_full_is_counted();
    event_ring_full_is_counted();
    shared_clock_toggled_under_drift();
    counters_near_2_to_the_40();
    return rig::finish("clock_domain_saturation");
}
