// SPDX-License-Identifier: GPL-3.0-or-later
//
// Hand-over of a held Match measurement (match_engine.h, "learn, then hold")
// between the audio thread and a control thread, in either direction: one
// writer, any reader, the same seqlock over lock-free atomic doubles as
// match_target_slot.h. The writer never waits and never allocates; a reader
// that raced a write is told so and reads again later.
//
// One writer per slot. The processor keeps two: one the audio thread writes
// (what it learned, for a state save) and one control threads write under
// their own mutex (what a state load restores).
#pragma once

#include <array>
#include <atomic>
#include <cstdint>

#include "sonora/rt.h"
#include "sonora/tonaltrim/match_geometry.h"

namespace sonora::tonaltrim {

class MatchLearnedSlot {
public:
    static_assert(std::atomic<double>::is_always_lock_free, "the audio thread must never take a lock here");

    // The one writer. `present` false: nothing is held (db is not read).
    // `frames`: how much signal the measurement is the mean of. `outside`: its
    // kMatchOutsideZones values (null: 0, not known).
    void write(const double* db, std::uint32_t count, bool present, std::uint64_t frames,
               const double* outside = nullptr) noexcept SONORA_RT {
        const std::uint32_t s = seq_.load(std::memory_order_relaxed);
        seq_.store(s + 1, std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_release);
        const bool ok = present && count <= kMatchMaxGridPoints;
        if (ok) {
            for (std::uint32_t i = 0; i < count; ++i) db_[i].store(db[i], std::memory_order_relaxed);
        }
        for (std::uint32_t z = 0; z < kMatchOutsideZones; ++z)
            outside_[z].store(ok && outside != nullptr ? outside[z] : 0.0, std::memory_order_relaxed);
        count_.store(ok ? count : 0, std::memory_order_relaxed);
        frames_.store(ok ? static_cast<double>(frames) : 0.0, std::memory_order_relaxed);
        seq_.store(s + 2, std::memory_order_release);
    }

    // 0 until the first write, then a new value after every one.
    std::uint32_t generation() const noexcept SONORA_RT { return seq_.load(std::memory_order_acquire) >> 1; }

    // The points of what is held, 0 for nothing: what a reader whose grid is
    // of another size leaves alone.
    std::uint32_t count() const noexcept SONORA_RT { return count_.load(std::memory_order_acquire); }

    // False when a write was under way: nothing is to be trusted, read again.
    // Otherwise `present` says whether a measurement of exactly `count`
    // points is held, and db and frames have it.
    bool read(double* db, std::uint32_t count, bool& present, std::uint64_t& frames,
              double* outside = nullptr) const noexcept SONORA_RT {
        const std::uint32_t s1 = seq_.load(std::memory_order_acquire);
        if ((s1 & 1u) != 0u) return false;
        const std::uint32_t have = count_.load(std::memory_order_relaxed);
        const bool p = have != 0 && have == count;
        if (p) {
            for (std::uint32_t i = 0; i < count; ++i) db[i] = db_[i].load(std::memory_order_relaxed);
        }
        if (outside != nullptr) {
            for (std::uint32_t z = 0; z < kMatchOutsideZones; ++z)
                outside[z] = p ? outside_[z].load(std::memory_order_relaxed) : 0.0;
        }
        const double f = frames_.load(std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_acquire);
        if (seq_.load(std::memory_order_relaxed) != s1) return false;
        present = p;
        frames = p ? static_cast<std::uint64_t>(f) : 0;
        return true;
    }

private:
    std::atomic<std::uint32_t> seq_{0};
    std::atomic<std::uint32_t> count_{0};
    // A double, like the values: lock free wherever they are, which a 64-bit
    // integer is not on every target; exact far beyond any session's length.
    std::atomic<double> frames_{0.0};
    std::array<std::atomic<double>, kMatchOutsideZones> outside_{};
    std::array<std::atomic<double>, kMatchMaxGridPoints> db_{};
};

}  // namespace sonora::tonaltrim
