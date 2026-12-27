// SPDX-License-Identifier: GPL-3.0-or-later
//
// Hand-over of a Match target from a control thread to the audio thread, the
// same seqlock over lock-free atomic doubles as target_slot.h but sized for
// the match grid (up to kMatchMaxGridPoints points, db and weight). The
// writer never waits for the audio thread, the reader never waits for the
// writer (a torn read is reported and retried next block), neither allocates
// in the read. A file that cannot be read or parsed changes nothing.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include "sonora/rt.h"
#include "sonora/tonaltrim/match_geometry.h"
#include "sonora/tonaltrim/match_target.h"

namespace sonora::tonaltrim {

// What a target covers of the band (match_target.h, MatchTarget::cover_*).
struct MatchTargetCover {
    std::uint32_t first = 0, last = 0;
    double low_hz = 0.0, high_hz = 0.0;
};

class MatchTargetSlot {
public:
    static_assert(std::atomic<double>::is_always_lock_free, "the audio thread must never take a lock to read a target");

    // A grid of a few thousand points at 20 bytes each: the file is capped so
    // a recording picked by mistake is never slurped into memory.
    static constexpr std::size_t kMaxFileBytes = 2 * 1024 * 1024;

    // Control thread, before any load: the grid the files are resampled to.
    // Another one later (a change of role) resamples what is loaded.
    void set_grid(const std::vector<double>& grid_hz, const MatchGridSpec& spec = kGuitarMatchGrid);

    // Control threads. An empty path clears the target (no target: 0 dB).
    bool load(const std::string& path, std::string& error);
    // Control threads. Points already measured (a recording analysed as a
    // reference), resampled onto the grid like a file's and kept under `path`.
    bool load_points(const std::string& path, const std::vector<double>& hz, const std::vector<double>& db,
                     std::string& error);
    std::string path() const;

    // Audio thread. Changes after every publish; 0 until the first.
    std::uint32_t generation() const noexcept SONORA_RT { return seq_.load(std::memory_order_acquire) >> 1; }
    // Audio thread. True with the first `count` values copied; `present` says
    // whether a target is set. False when a load was publishing right then.
    bool read(double* db, double* weight, std::uint32_t count, bool& present,
              MatchTargetCover* cover = nullptr) const noexcept SONORA_RT;

private:
    // The points on the grid, checked. False leaves everything as it was.
    bool resample(const MatchPoints& points, MatchTarget& out, std::string& error) const;
    void publish(const MatchTarget* target) noexcept;  // null: none

    mutable std::mutex mutex_;  // control threads only
    std::string path_;
    std::vector<double> grid_hz_;
    MatchGridSpec spec_ = kGuitarMatchGrid;
    MatchPoints points_;  // what is loaded, as its file had it; empty: nothing
    std::atomic<std::uint32_t> seq_{0};
    std::atomic<bool> present_{false};
    std::atomic<std::uint32_t> cover_first_{0}, cover_last_{0};
    std::atomic<double> cover_low_hz_{0.0}, cover_high_hz_{0.0};
    std::array<std::atomic<double>, kMatchMaxGridPoints> db_{};
    std::array<std::atomic<double>, kMatchMaxGridPoints> weight_{};
};

}  // namespace sonora::tonaltrim
