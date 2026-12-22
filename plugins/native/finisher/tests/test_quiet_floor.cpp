// SPDX-License-Identifier: GPL-3.0-or-later
//
// The behaviour-neutral seams of ADR-0356 section 18 and their one user,
// Modern's quiet floor (modern/quiet_floor.h):
//   1. each seam's default is the frozen Classic constant, and the constants
//      are the frozen values: an edit of either fails here, before any
//      golden has to explain it;
//   2. apply_quiet_floor sets the Modern values with a role and puts the
//      Classic defaults back without one;
//   3. process() does not allocate through the held branches: quiet pink
//      (about -55 dBFS, under the floor) then a programme, Track and Master
//      with a role, the engine toggled every 100 blocks.
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <vector>

#include "check.h"
#include "onset_signals.h"
#include "sonora/finisher/modern/quiet_floor.h"
#include "sonora/finisher/processor.h"
#include "sonora/native/finisher.h"
#include "sonora/tonaltrim/config.h"

namespace {
std::atomic<bool> g_counting{false};
std::atomic<long> g_allocations{0};
}  // namespace

void* operator new(std::size_t n) {
    if (g_counting.load(std::memory_order_relaxed)) g_allocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(n == 0 ? 1 : n)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

namespace {

namespace fin = sonora::finisher;
using namespace sonora::native::finisher_params;
constexpr double kFs = 48000.0;
constexpr std::uint32_t kBlock = 128;

int test_frozen_defaults() {
    CHECK(fin::LoudnessMatch::kGateLufs == -60.0);
    CHECK(fin::Dynamics::kFreezePower == 1e-6);
    CHECK(sonora::tonaltrim::kSilencePower == 1e-6);
    fin::LoudnessMatch level;
    fin::Dynamics dynamics;
    fin::FinisherCore core;
    CHECK(level.gate_lufs() == fin::LoudnessMatch::kGateLufs);
    CHECK(dynamics.freeze_power() == fin::Dynamics::kFreezePower);
    CHECK(core.quiet_floor() == 0.0);  // under kSilencePower: Classic's own test decides
    CHECK(core.dynamics().freeze_power() == fin::Dynamics::kFreezePower);
    return 0;
}

int test_apply_and_restore() {
    fin::LoudnessMatch level;
    fin::FinisherCore core;
    fin::modern::apply_quiet_floor(true, core, level);
    CHECK(core.quiet_floor() == fin::modern::kQuietFloorPower);
    CHECK(core.dynamics().freeze_power() == fin::modern::kQuietFloorPower);
    CHECK(level.gate_lufs() == fin::modern::kQuietFloorDb);
    CHECK(std::fabs(10.0 * std::log10(fin::modern::kQuietFloorPower) - fin::modern::kQuietFloorDb) < 1e-9);
    fin::modern::apply_quiet_floor(false, core, level);
    CHECK(core.quiet_floor() == 0.0);
    CHECK(core.dynamics().freeze_power() == fin::Dynamics::kFreezePower);
    CHECK(level.gate_lufs() == fin::LoudnessMatch::kGateLufs);
    return 0;
}

int test_no_allocation(fin::Variant v) {
    const bool master = v == fin::Variant::Master;
    auto p = fin::make_processor(v);
    p->set_param(master ? kMasterRole : kTrackRole, 1.0f);
    CHECK(p->prepare(kFs, kBlock, 2));
    std::vector<float> x = onset_test::bleed_then_phrase(3.0, 2.0, -55.0, -16.0);
    std::vector<float> y(x.size());
    const sonora::native::Transport tr;
    const std::uint32_t engine = master ? kMasterEngine : kTrackEngine;
    g_allocations.store(0);
    std::size_t block = 0;
    for (std::size_t at = 0; at + kBlock <= x.size(); at += kBlock, ++block) {
        const sonora::native::ParamEvent ev{0, engine, static_cast<float>((block / 100) % 2 == 0 ? 1 : 0)};
        const float* in[2] = {&x[at], &x[at]};
        float* out[2] = {&y[at], &y[at]};
        g_counting.store(true);
        p->process(sonora::native::AudioBuffers{in, out, nullptr, 2, 0, kBlock}, block % 100 == 0 ? &ev : nullptr,
                   block % 100 == 0 ? 1u : 0u, tr);
        g_counting.store(false);
    }
    std::printf("%s: %ld allocations in %zu blocks\n", master ? "Master" : "Track", g_allocations.load(), block);
    CHECK(g_allocations.load() == 0);
    for (float s : y) CHECK(std::isfinite(s));
    return 0;
}

}  // namespace

int main() {
    int r = test_frozen_defaults();
    r = r != 0 ? r : test_apply_and_restore();
    r = r != 0 ? r : test_no_allocation(fin::Variant::Track);
    r = r != 0 ? r : test_no_allocation(fin::Variant::Master);
    if (r == 0) std::printf("native_finisher_quiet_floor: ok\n");
    return r;
}
