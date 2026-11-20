// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0296's bench, as ctest runs it (label perf, serial): 250 SetMix on
// 100 tracks x 200 regions, transport Rolling, flooded as a fast drag
// sends them. Gated on counts, which do not depend on the host: no plan
// built, fewer than 500 allocations per move (process wide, every thread).
// The drain time is printed, not gated (the research note's figure on the
// old code: not finished in 280 s; the plan's budget: under 3 s).
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <new>

#include "mix_move_rig.h"

namespace {
std::atomic<uint64_t> g_allocations{0};
}  // namespace

void* operator new(std::size_t n) {
    g_allocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(n == 0 ? 1 : n)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

int main() {
    constexpr int kTracks = 100;
    constexpr int kRegions = 200;
    constexpr int kMoves = 250;
    const auto dir = mix_move::fs::temp_directory_path() / "sonora_measure_mix_move";
    mix_move::fs::remove_all(dir);
    mix_move::Rig rig(dir, kTracks, kRegions);
    if (!rig.ok || !rig.roll() || !rig.sync()) {
        std::fprintf(stderr, "FAIL: the rig did not start rolling\n");
        return 1;
    }
    // Encoded before the clock starts: the client's work is not the engine's.
    std::vector<sonora::api::ModelRequest> moves(kMoves);
    for (int i = 0; i < kMoves; ++i) {
        moves[i].action = sonora::api::ModelAction::Apply;
        std::string why;
        const sonora::model::Operation op =
            mix_move::set_mix(rig.start, i % kTracks, 0.0f, (i % 2 == 0) ? 0.25f : -0.25f);
        if (!sonora::model::encode_operation(op, moves[i].op, why)) return 1;
    }
    rig.inbox.replies.reserve(4 * kMoves);
    const uint64_t plans_before = rig.plans();
    const uint64_t allocs_before = g_allocations.load();
    const auto t0 = std::chrono::steady_clock::now();
    uint64_t last = 0;
    for (const auto& m : moves) last = rig.engine->submit(m);
    const bool answered = rig.await(last) != nullptr && rig.sync();
    const double ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    const uint64_t allocs = g_allocations.load() - allocs_before;
    const uint64_t plans = rig.plans() - plans_before;
    const double per_move = static_cast<double>(allocs) / kMoves;
    std::printf("%d SetMix on %dx%d rolling: drained in %.1f ms, %llu plans built,"
                " %.0f allocations per move\n",
                kMoves, kTracks, kRegions, ms, static_cast<unsigned long long>(plans), per_move);
    if (!answered) {
        std::fprintf(stderr, "FAIL: the moves were not all answered\n");
        return 1;
    }
    if (rig.session.transport().state() != sonora::TransportState::Rolling) {
        std::fprintf(stderr, "FAIL: the transport stopped rolling\n");
        return 1;
    }
    if (plans != 0) {
        std::fprintf(stderr, "FAIL: %llu plans built for mix-only moves\n",
                     static_cast<unsigned long long>(plans));
        return 1;
    }
    if (per_move >= 500.0) {
        std::fprintf(stderr, "FAIL: %.0f allocations per move (budget 500)\n", per_move);
        return 1;
    }
    return 0;
}
