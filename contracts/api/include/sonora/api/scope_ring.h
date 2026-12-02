// SPDX-License-Identifier: GPL-3.0-or-later
//
// The loudness monitor's scope ring and its readings (ADR-0354 §2-3, state
// layout 14). One monitor tap watches one strip at a time (off, the Master,
// an aux bus or a track, SetLoudnessMonitorSource in loudness_monitor.h);
// its post-fader stereo signal, decimated to about 12 kHz by plain sample
// picking, lands in an overwrite ring the UI draws as a goniometer.
//
// Single producer, any reader, no back-pressure: the producer never waits,
// a slow reader loses pairs, never stalls anyone. The algorithm is
// sonora/pair_ring.h's (common/base). Pairs belong to the source named by
// `generation`: a source switch stores generation_start (the first index of
// the new source) and then bumps generation, and copy_latest() never hands
// out a pair of an older source.
//
// Header-only and platform-free: it lives in the shared state block, after
// the interfaces (state_block.h), and the UI includes it.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

#include "sonora/pair_ring.h"

namespace sonora::api {

// 8192 pairs: 680 ms at 12 kHz, so a reader at 10 Hz or faster loses none.
constexpr std::uint32_t kScopeRingPairs = 8192;
// What a reader takes per frame (ADR-0354 Unverified: 2048 points drawn).
constexpr std::uint32_t kScopeReadMaxPairs = 2048;
// The decimated rate aimed at: decimation = max(1, round(sample_rate / it)).
constexpr std::uint32_t kScopeTargetRate = 12000;

// Append-only. The same numbering as the command's (loudness_monitor.h).
enum class MonitorSourceKind : std::uint32_t { Off = 0, Master = 1, Bus = 2, Track = 3 };

struct ScopePair {
    float left = 0.0f;
    float right = 0.0f;
};

struct alignas(64) ScopeRing {
    // Pairs ever written, across sources; stored with release after each pair.
    std::atomic<std::uint64_t> write_count;
    // Index of the current source's first pair; stored before generation.
    std::atomic<std::uint64_t> generation_start;
    // Changes on every source switch (and reset), so a reader clears its
    // persistence. 0 until the first source.
    std::atomic<std::uint32_t> generation;
    std::atomic<std::uint32_t> source_kind;   // MonitorSourceKind
    // Track index (CommandRequest::target's numbering) or bus index in
    // display order; 0 for Off and Master.
    std::atomic<std::uint32_t> source_id;
    std::atomic<std::uint32_t> decimation;    // fixed for the session
    std::atomic<std::uint32_t> sample_rate;   // of the session, before decimation
    alignas(64) std::atomic<std::uint64_t> pairs[kScopeRingPairs];
};

static_assert(std::atomic<std::uint64_t>::is_always_lock_free, "scope pairs in shared memory");
static_assert(sizeof(ScopePair) == 2 * sizeof(float), "a pair is two floats");
static_assert(sizeof(ScopeRing) == 64 + std::size_t{kScopeRingPairs} * 8,
              "ScopeRing: one header line, then 64 KiB of pairs");
static_assert(alignof(ScopeRing) == 64, "ScopeRing on its own cache line");

// The producer's side (the engine's publisher, the fake). Never waits.
inline void scope_ring_write(ScopeRing& ring, const ScopePair* pairs, std::size_t n) noexcept {
    for (std::size_t i = 0; i < n; ++i) {
        pair_ring_push(ring.pairs, kScopeRingPairs, ring.write_count, pairs[i].left,
                       pairs[i].right);
    }
}

// A new source from the next pair on. `generation` must differ from the
// current one; the caller keeps the counter.
inline void scope_ring_switch(ScopeRing& ring, std::uint32_t generation, MonitorSourceKind kind,
                              std::uint32_t source_id) noexcept {
    ring.source_kind.store(static_cast<std::uint32_t>(kind), std::memory_order_relaxed);
    ring.source_id.store(source_id, std::memory_order_relaxed);
    ring.generation_start.store(ring.write_count.load(std::memory_order_relaxed),
                                std::memory_order_relaxed);
    ring.generation.store(generation, std::memory_order_release);
}

// The reader's helper: the newest `max` (at most kScopeReadMaxPairs is the
// convention, any number works) pairs of the current source, oldest first.
// Pairs overwritten while it copied are dropped. `generation_out`, if
// given, is the generation the copy belongs to.
inline std::size_t copy_latest(const ScopeRing& ring, ScopePair* out, std::size_t max,
                               std::uint32_t* generation_out = nullptr) noexcept {
    const std::uint32_t gen = ring.generation.load(std::memory_order_acquire);
    const std::uint64_t from = ring.generation_start.load(std::memory_order_relaxed);
    if (generation_out != nullptr) *generation_out = gen;
    return pair_ring_copy(ring.pairs, kScopeRingPairs, ring.write_count, from,
                          reinterpret_cast<float*>(out), max, nullptr);
}

}  // namespace sonora::api
