// SPDX-License-Identifier: GPL-3.0-or-later
// Regressions from the clock domain's RT audit (ADR-0289 §2): a master
// period longer than max_period is refused and silent, never read past the
// output; a follower whose frame clock stalls unlocks and locks again; a
// follower whose counter goes backwards is marked and the servo resyncs;
// the resampler's taps run with denormals flushed.
#include <cmath>

#include "scripted.h"
#include "sonora/dsp/denormals.h"

namespace {

constexpr int64_t kPpb = 200 * 1000;
// The audit's cause value for a backwards jump of the follower's counter.
constexpr auto kClockReset = static_cast<cd::DiscontinuityCause>(4);

bool ratio_near(double ratio, int64_t ppb) {
    return std::fabs((ratio - 1.0) * 1e9 - static_cast<double>(ppb)) < 50e3;
}

void oversize_period_is_refused_and_silent() {
    scripted::Options o;
    auto r = std::make_unique<scripted::Rig>(o);
    for (int k = 0; k < 50; ++k) r->step();
    r->set.buffer_frames_ = o.period + 1;
    CHECK(r->domain.arm_refusal().find("period") != std::string::npos);
    // A whole buffer of max_period frames; the caller reads no more than it.
    r->domain.process(r->origin + r->master, o.period + 1);
    const float* in = r->domain.input(0, 0);
    std::size_t loud = 0;
    for (uint32_t f = 0; f < o.period; ++f) loud += in[f] != 0.0f;
    CHECK(loud == 0);
    // FollowerInput on its own, the same way.
    r->follower().pull(r->master, r->set.frames(1), o.period + 1);
    loud = 0;
    for (uint32_t f = 0; f < o.period; ++f) loud += r->follower().channel(0)[f] != 0.0f;
    CHECK(loud == 0);
}

void stall_unlocks_and_relocks() {
    scripted::Options o;
    o.drift_ppb = kPpb;
    auto r = std::make_unique<scripted::Rig>(o);
    CHECK(r->step_until_locked(5000) <= 5000);
    r->stalled = true;
    uint32_t unlocked_after = 0;
    for (uint32_t k = 1; k <= 200; ++k) {
        r->step();
        if (unlocked_after == 0 && r->follower().lock_state() == cd::LockState::Locking) unlocked_after = k;
    }
    std::printf("stall: unlocked after %u periods\n", unlocked_after);
    CHECK(unlocked_after >= 1 && unlocked_after <= 4);
    CHECK(!r->domain.arm_refusal().empty());
    r->stalled = false;
    const uint32_t relocked = r->step_until_locked(3000);
    std::printf("stall: relocked %u periods after resume, ratio %+.1f ppm\n", relocked,
                (r->follower().ratio() - 1.0) * 1e6);
    CHECK(relocked <= 3000);
    CHECK(ratio_near(r->follower().ratio(), kPpb));
    const uint32_t underruns = r->follower().underruns();
    for (int k = 0; k < 2000; ++k) r->step();
    CHECK(r->follower().underruns() == underruns);
    CHECK(r->follower().lock_state() == cd::LockState::Locked);
}

void rewind_is_marked_and_resyncs() {
    scripted::Options o;
    o.drift_ppb = kPpb;
    auto r = std::make_unique<scripted::Rig>(o);
    CHECK(r->step_until_locked(5000) <= 5000);
    cd::Discontinuity d{};
    while (r->follower().pop_marker(d)) {
    }
    r->rewound = r->delivered / 2;
    // The rewound period lands after this step's master callback; the next
    // one reads it.
    r->step();
    r->step();
    int resets = 0;
    while (r->follower().pop_marker(d)) resets += d.cause == kClockReset;
    CHECK(resets == 1);
    const uint32_t relocked = r->step_until_locked(3000);
    std::printf("rewind: relocked after %u periods\n", relocked);
    CHECK(relocked <= 3000);
    CHECK(ratio_near(r->follower().ratio(), kPpb));
    const uint32_t underruns = r->follower().underruns();
    for (int k = 0; k < 2000; ++k) r->step();
    CHECK(r->follower().underruns() == underruns);
    CHECK(r->follower().lock_state() == cd::LockState::Locked);
}

float tiny(uint64_t) { return 1e-39f; }

void denormals_are_flushed() {
    if (!sonora::dsp::flush_to_zero_supported()) {
        std::printf("denormals: no flush-to-zero on this target, skipped\n");
        return;
    }
    CHECK(!sonora::dsp::flush_to_zero_active());
    scripted::Options o;
    o.drift_ppb = kPpb;
    o.signal = tiny;
    o.capture_frames = 400 * o.period;
    auto r = std::make_unique<scripted::Rig>(o);
    for (int k = 0; k < 400; ++k) r->step();
    // Until the servo first moves the ratio the resampler copies, and a copy
    // carries the device's subnormals through untouched without costing a
    // cycle; the taps run from then on.
    std::size_t subnormal = 0;
    for (std::size_t m = 100 * o.period; m < r->out.size(); ++m) subnormal += r->out[m] != 0.0f;
    std::printf("denormals: %zu subnormal output samples\n", subnormal);
    CHECK(subnormal == 0);
    // The guard puts the caller's mode back.
    CHECK(!sonora::dsp::flush_to_zero_active());
}

}  // namespace

int main() {
    oversize_period_is_refused_and_silent();
    stall_unlocks_and_relocks();
    rewind_is_marked_and_resyncs();
    denormals_are_flushed();
    return rig::finish("clock_domain_hardening");
}
