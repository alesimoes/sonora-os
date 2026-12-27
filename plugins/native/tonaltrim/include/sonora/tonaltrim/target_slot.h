// SPDX-License-Identifier: GPL-3.0-or-later
//
// The "target" file slot's data (ADR-0333 5a): a JSON shape read and parsed
// on a control thread, handed to the audio thread as the finished 24 values.
// The hand-over is a seqlock over lock-free atomic doubles: the writer never
// waits for the audio thread, the reader never waits for the writer (a torn
// read is reported and the caller keeps what it had), and neither allocates.
// A file that cannot be read or parsed changes nothing: the previous shape
// and path stay.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include "sonora/rt.h"
#include "sonora/tonaltrim/config.h"

namespace sonora::tonaltrim {

class TargetSlot {
public:
    static_assert(std::atomic<double>::is_always_lock_free, "the audio thread must never take a lock to read a target");

    // Largest file read: a 128-point shape is a few KB and a measured
    // spectrum of 16384 points with weights about 400 KB (the cap is Match's,
    // match_target_slot.h); this only keeps a wrong file (a recording) from
    // being slurped into memory.
    static constexpr std::size_t kMaxFileBytes = 2 * 1024 * 1024;

    // Control threads. An empty path clears to Neutral (all zero). On failure
    // `error` says why and nothing changes.
    bool load(const std::string& path, std::string& error);
    // Control threads. A spectrum already measured (a recording analysed as a
    // reference: target.h, target_from_spectrum), kept under `path`. On
    // failure `error` says why and nothing changes.
    bool load_spectrum(const std::string& path, const std::vector<double>& hz, const std::vector<double>& db,
                       std::string& error);
    std::string path() const;

    // Audio thread. True with `out` set to the current shape; false when a
    // load was publishing at that instant (try again next block).
    bool read(std::array<double, kBands>& out) const noexcept SONORA_RT;

private:
    void publish(const std::array<double, kBands>& shape) noexcept;

    mutable std::mutex mutex_;  // control threads only: serialises loads, guards path_
    std::string path_;
    std::atomic<std::uint32_t> seq_{0};
    std::array<std::atomic<double>, kBands> values_{};
};

}  // namespace sonora::tonaltrim
