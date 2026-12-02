// SPDX-License-Identifier: GPL-3.0-or-later
//
// An overwrite ring of stereo float pairs: one producer that never waits,
// any number of readers that never block it (ADR-0354 §2). The audio thread
// writes the loudness monitor's scope into one (engine/core MonitorTap), and
// the state block's ScopeRing is the same algorithm in shared memory
// (contracts/api scope_ring.h), so both use these functions on their own
// storage.
//
// A pair is packed into one 8-byte atomic, so a reader never sees half of a
// pair and the cells are plain atomics in shared memory. `count` is the
// number of pairs ever written; pair i lives in slot i % capacity.
//
// Order: for pair i the producer issues a release fence, stores the slot,
// then stores count = i + 1 with release. A reader loads count (acquire),
// copies cells, issues an acquire fence and loads count again. A slot it
// read that was being overwritten by pair j was stored after the fence that
// followed count = j, so the second load sees at least j: every pair index
// below count2 + 1 - capacity may be torn and is dropped.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace sonora {

inline std::uint64_t pack_pair(float left, float right) noexcept {
    std::uint32_t l = 0;
    std::uint32_t r = 0;
    std::memcpy(&l, &left, sizeof l);
    std::memcpy(&r, &right, sizeof r);
    return (std::uint64_t{r} << 32) | l;
}

inline void unpack_pair(std::uint64_t bits, float& left, float& right) noexcept {
    const auto l = static_cast<std::uint32_t>(bits);
    const auto r = static_cast<std::uint32_t>(bits >> 32);
    std::memcpy(&left, &l, sizeof left);
    std::memcpy(&right, &r, sizeof right);
}

// The producer's side: one pair. Bounded, no loop, no wait.
inline void pair_ring_push(std::atomic<std::uint64_t>* cells, std::size_t capacity,
                           std::atomic<std::uint64_t>& count, float left,
                           float right) noexcept {
    const std::uint64_t i = count.load(std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
    cells[i % capacity].store(pack_pair(left, right), std::memory_order_relaxed);
    count.store(i + 1, std::memory_order_release);
}

// A reader's side: copies into `out` (2 floats a pair, left first) at most
// `max` of the newest pairs whose index is at least `from`, oldest first,
// and returns how many it kept. `*first` is the index of out[0] (of the
// next pair to come when none is kept). Pairs overwritten while it read
// are dropped from the front.
inline std::size_t pair_ring_copy(const std::atomic<std::uint64_t>* cells, std::size_t capacity,
                                  const std::atomic<std::uint64_t>& count, std::uint64_t from,
                                  float* out, std::size_t max, std::uint64_t* first) noexcept {
    const std::uint64_t end = count.load(std::memory_order_acquire);
    std::uint64_t start = end > capacity ? end - capacity : 0;
    if (start < from) start = from;
    if (start > end) start = end;
    if (end - start > max) start = end - max;
    const auto n = static_cast<std::size_t>(end - start);
    for (std::size_t k = 0; k < n; ++k) {
        unpack_pair(cells[(start + k) % capacity].load(std::memory_order_relaxed), out[2 * k],
                    out[2 * k + 1]);
    }
    std::atomic_thread_fence(std::memory_order_acquire);
    const std::uint64_t after = count.load(std::memory_order_relaxed);
    const std::uint64_t torn_below = after + 1 > capacity ? after + 1 - capacity : 0;
    std::size_t drop = 0;
    if (torn_below > start) {
        drop = torn_below - start >= n ? n : static_cast<std::size_t>(torn_below - start);
        if (drop != 0 && drop < n) std::memmove(out, out + 2 * drop, (n - drop) * 2 * sizeof(float));
    }
    if (first != nullptr) *first = drop == n ? end : start + drop;
    return n - drop;
}

}  // namespace sonora
