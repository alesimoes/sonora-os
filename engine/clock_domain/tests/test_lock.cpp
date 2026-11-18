// SPDX-License-Identifier: GPL-3.0-or-later
// Lock and the shared clock (ADR-0289 §2): arming is refused until the
// follower locks, which it does in a bounded number of periods; a follower
// beyond +-1000 ppm never locks and its ratio stays within the bound
// (1000 ppm and 100 of headroom); and
// on a shared clock (ADR-0125) the ratio is exactly 1 and the follower's
// frames come out bit for bit, delayed by latency_frames().
#include <cmath>

#include "rig.h"

namespace {

void start_up_lock() {
    rig::Options o;
    o.drift_ppb = 200 * 1000;
    o.capture_frames = 0;
    auto r = std::make_unique<rig::Rig>(o);
    CHECK(!r->domain.arm_refusal().empty());
    for (int k = 0; k < 10; ++k) r->set.step();
    CHECK(r->follower().lock_state() == cd::LockState::Locking);
    CHECK(r->domain.arm_refusal().find("not locked") != std::string::npos);
    const uint32_t locked = r->step_until_locked(5000);
    std::printf("+200 ppm locks after %u periods\n", locked);
    CHECK(locked <= 5000);
    CHECK(r->domain.arm_refusal().empty());
}

void bounded() {
    rig::Options o;
    o.drift_ppb = 1500 * 1000;
    auto r = std::make_unique<rig::Rig>(o);
    double top = 0.0;
    for (int k = 0; k < 6000; ++k) {
        r->set.step();
        top = std::max(top, r->follower().ratio());
        CHECK(r->follower().lock_state() == cd::LockState::Locking);
    }
    std::printf("+1500 ppm: ratio held at %.2f ppm\n", (top - 1.0) * 1e6);
    // The bound: the 1000 ppm a follower may drift, plus the headroom that
    // lets one at the edge pull its fill back.
    CHECK(top <= 1.0 + 1100e-6 + 1e-12);
    CHECK(top >= 1.0 + 1099e-6);
    CHECK(!r->domain.arm_refusal().empty());
    // The fill it cannot hold is put back by marked drops, never silently.
    cd::Discontinuity d{};
    int recentres = 0;
    while (r->follower().pop_marker(d)) {
        CHECK(d.frames < 0);
        CHECK(d.cause == cd::DiscontinuityCause::Recentre || d.cause == cd::DiscontinuityCause::RingOverrun);
        if (d.cause == cd::DiscontinuityCause::Recentre) ++recentres;
    }
    CHECK(recentres > 0);
    CHECK(r->follower().lost_markers() == 0);
}

void shared_clock_is_a_copy() {
    constexpr uint32_t kPeriods = 2000;
    rig::Options o;
    o.signal = rig::pattern;
    o.shared_clock = true;
    o.capture_frames = static_cast<std::size_t>(kPeriods) * o.period;
    auto r = std::make_unique<rig::Rig>(o);
    r->set.step();
    CHECK(r->follower().lock_state() == cd::LockState::Pinned);
    CHECK(r->domain.arm_refusal().empty());
    for (uint32_t k = 1; k < kPeriods; ++k) r->set.step();
    CHECK(r->follower().ratio() == 1.0);
    const uint64_t latency = r->follower().latency_frames();
    std::printf("shared clock: latency %llu frames\n", static_cast<unsigned long long>(latency));
    CHECK(latency == 3 * o.period + 17);
    const std::vector<float>& out = r->master.out;
    std::size_t wrong = 0;
    for (std::size_t m = 0; m < out.size(); ++m) {
        const float want = m < latency ? 0.0f : rig::pattern(m - latency);
        if (out[m] != want) ++wrong;
    }
    CHECK(out.size() == o.capture_frames);
    CHECK(wrong == 0);
    cd::Discontinuity d{};
    CHECK(!r->follower().pop_marker(d));
}

}  // namespace

int main() {
    start_up_lock();
    bounded();
    shared_clock_is_a_copy();
    return rig::finish("clock_domain_lock");
}
