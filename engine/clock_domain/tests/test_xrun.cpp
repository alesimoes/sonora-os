// SPDX-License-Identifier: GPL-3.0-or-later
// Follower xruns (ADR-0289 §2). A dropped period is replaced in place by
// exactly that many frames of silence: one DeviceGap marker of exactly one
// period, at the master frame where the silence is heard, and the sine's
// delay after it is the delay before. A follower that stalls for three
// periods and then catches up runs the ring dry and then over; the jumps
// are marked, and the delay after moves by exactly their sum.
#include <cmath>

#include "rig.h"

namespace {

constexpr uint32_t kPeriod = 256;
constexpr std::size_t kBlock = 4800;
constexpr double kDrift = 100e-6;

void dropped_period() {
    constexpr uint32_t kPeriods = 5000;
    rig::Options o;
    o.drift_ppb = 100 * 1000;
    o.capture_frames = static_cast<std::size_t>(kPeriods) * kPeriod;
    auto r = std::make_unique<rig::Rig>(o);
    const uint32_t locked = r->step_until_locked(3500);
    CHECK(locked <= 3500);
    for (uint32_t k = locked; k < 4000; ++k) r->set.step();
    r->set.inject_xrun(1);
    for (uint32_t k = 4000; k < kPeriods; ++k) r->set.step();

    CHECK(r->set.xruns(1) == 1);
    cd::Discontinuity d{};
    CHECK(r->follower().pop_marker(d));
    CHECK(d.cause == cd::DiscontinuityCause::DeviceGap);
    CHECK(d.frames == kPeriod);
    cd::Discontinuity extra{};
    CHECK(!r->follower().pop_marker(extra));
    CHECK(r->follower().underruns() == 0);
    CHECK(r->follower().overruns() == 0);

    const std::vector<float>& out = r->master.out;
    std::printf("dropped period: marker at master frame %llu, %lld frames\n",
                static_cast<unsigned long long>(d.master_frame), static_cast<long long>(d.frames));
    // The sinc's taps reach 16 frames into the hole from each side.
    CHECK(d.master_frame > 4000ull * kPeriod && d.master_frame + kPeriod < out.size());
    float loudest = 0.0f;
    for (std::size_t m = d.master_frame + 20; m + 20 < d.master_frame + kPeriod; ++m) {
        loudest = std::max(loudest, std::fabs(out[m]));
    }
    CHECK(loudest < 1e-3f);
    CHECK(std::fabs(out[d.master_frame - 40]) + std::fabs(out[d.master_frame - 30]) > 0.0f);
    const double before = rig::delay_frames(out, d.master_frame - 40 - kBlock, kBlock, kDrift);
    const double after = rig::delay_frames(out, d.master_frame + kPeriod + 40, kBlock, kDrift);
    std::printf("  delay moved %.4f frames\n", rig::delay_diff(after, before, kDrift));
    CHECK(std::fabs(rig::delay_diff(after, before, kDrift)) <= 0.5);
}

void stall_then_burst() {
    constexpr uint32_t kPeriods = 5000;
    rig::Options o;
    o.drift_ppb = 100 * 1000;
    o.capture_frames = static_cast<std::size_t>(kPeriods) * kPeriod;
    // Follower period 4000 is three periods late; the ones behind it wait.
    o.jitter.assign(kPeriods + 100, 0);
    o.jitter[4000] = 3 * kPeriod;
    auto r = std::make_unique<rig::Rig>(o);
    const uint32_t locked = r->step_until_locked(3500);
    CHECK(locked <= 3500);
    for (uint32_t k = locked; k < kPeriods; ++k) r->set.step();

    int64_t shift = 0;
    uint64_t first = UINT64_MAX, last = 0;
    cd::Discontinuity d{};
    while (r->follower().pop_marker(d)) {
        CHECK(d.cause == cd::DiscontinuityCause::RingUnderrun || d.cause == cd::DiscontinuityCause::Recentre);
        std::printf("stall: %lld frames at master frame %llu (cause %u)\n", static_cast<long long>(d.frames),
                    static_cast<unsigned long long>(d.master_frame), static_cast<unsigned>(d.cause));
        shift += d.frames;
        first = std::min(first, d.master_frame);
        last = std::max(last, d.master_frame);
    }
    CHECK(first != UINT64_MAX);
    CHECK(r->follower().underruns() > 0);
    CHECK(r->follower().overruns() == 0);
    const std::vector<float>& out = r->master.out;
    const double before = rig::delay_frames(out, first - 40 - kBlock, kBlock, kDrift);
    const double after = rig::delay_frames(out, last + 4 * kPeriod, kBlock, kDrift);
    const double moved = rig::delay_diff(after, before + static_cast<double>(shift), kDrift);
    std::printf("  net shift %lld frames, unaccounted %.4f frames\n", static_cast<long long>(shift), moved);
    CHECK(std::fabs(moved) <= 0.5);
}

}  // namespace

int main() {
    dropped_period();
    stall_then_burst();
    return rig::finish("clock_domain_xrun");
}
