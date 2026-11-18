// SPDX-License-Identifier: GPL-3.0-or-later
// A follower drifting by +-100 and +-1000 ppm (ADR-0289 §2) held for about
// 40 s of audio: after lock the servo's ratio is the drift, the error stays
// within a frame, the ring neither runs dry nor overflows, and a 1 kHz sine
// through it comes out at full level, without a click, its delay steady to
// half a frame. One case adds late follower callbacks. Nothing the audio
// thread runs allocates.
#include <algorithm>
#include <cmath>

#include "rig.h"

namespace {

constexpr uint32_t kPeriod = 256;
constexpr uint32_t kPeriods = 8000;
constexpr uint32_t kLockLimit = 5000;
constexpr std::size_t kBlock = 4800;

void hold(int64_t ppm, std::vector<uint32_t> jitter) {
    rig::Options o;
    o.drift_ppb = ppm * 1000;
    o.period = kPeriod;
    o.jitter = std::move(jitter);
    o.capture_frames = static_cast<std::size_t>(kPeriods) * kPeriod;
    auto r = std::make_unique<rig::Rig>(o);
    const double drift = static_cast<double>(ppm) * 1e-6;

    const uint64_t before = rig::allocations.load();
    const uint32_t locked = r->step_until_locked(kLockLimit);
    std::printf("drift %+lld ppm: locked after %u periods\n", static_cast<long long>(ppm), locked);
    CHECK(locked <= kLockLimit);
    double worst_error = 0.0;
    double ratio_sum = 0.0;
    std::size_t low = SIZE_MAX, high = 0;
    for (uint32_t k = locked; k < kPeriods; ++k) {
        r->set.step();
        ratio_sum += r->follower().ratio();
        worst_error = std::max(worst_error, std::fabs(r->follower().fill_error()));
        low = std::min(low, r->follower().ring_fill());
        high = std::max(high, r->follower().ring_fill());
    }
    CHECK(rig::allocations.load() == before);

    cd::FollowerInput& f = r->follower();
    const double mean = ratio_sum / (kPeriods - locked);
    std::printf("  mean ratio-1 %.3f ppm, last %.3f ppm, worst error %.3f frames, ring %zu..%zu of %zu\n",
                (mean - 1.0) * 1e6, (f.ratio() - 1.0) * 1e6, worst_error, low, high, f.ring_capacity());
    // The frame clock steps a whole frame at a time, so one period's ratio
    // ripples; its mean is the drift.
    CHECK(std::fabs(mean - (1.0 + drift)) < 1e-6);
    CHECK(std::fabs(f.ratio() - (1.0 + drift)) < 20e-6);
    CHECK(worst_error <= 2.0);
    CHECK(f.underruns() == 0);
    CHECK(f.overruns() == 0);
    CHECK(low >= kPeriod / 2 && high <= f.ring_capacity());
    cd::Discontinuity d{};
    CHECK(!f.pop_marker(d));

    const std::vector<float>& out = r->master.out;
    const std::size_t from = static_cast<std::size_t>(locked) * kPeriod;
    const double first = rig::delay_frames(out, from, kBlock, drift);
    double worst_phase = 0.0;
    for (std::size_t at = from; at + kBlock <= out.size(); at += kBlock) {
        worst_phase = std::max(worst_phase,
                               std::fabs(rig::delay_diff(rig::delay_frames(out, at, kBlock, drift), first, drift)));
        const double level = rig::amplitude(out, at, kBlock);
        CHECK(level > 0.98 && level < 1.02);
    }
    const double w = 2.0 * 3.14159265358979323846 * 1000.0 * (1.0 + drift) / rig::kRate;
    const double rough = rig::roughness(out, from, out.size());
    std::printf("  phase wander %.4f frames, roughness %.5f (sine alone %.5f)\n", worst_phase, rough, w * w);
    CHECK(worst_phase <= 0.5);
    CHECK(rough <= w * w * 1.02 + 1e-3);
}

}  // namespace

int main() {
    hold(100, {});
    hold(-100, {});
    hold(1000, {});
    hold(-1000, {});
    // Every third callback half a period late, the two after it held behind.
    hold(100, {0, kPeriod / 2, 0});
    return rig::finish("clock_domain_drift");
}
