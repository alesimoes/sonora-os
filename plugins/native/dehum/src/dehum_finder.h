// SPDX-License-Identifier: GPL-3.0-or-later
//
// Finds the mains: runs the hum trackers (one for the chosen mains, or one
// at 50 Hz and one at 60 Hz in Auto until one of them fits), decides between
// them, notices when the hum has gone and starts again. Both engines (Track
// and Notch) read the frequency and the template from here.
#pragma once

#include <cstdint>

#include "sonora/dsp/hum_tracker.h"
#include "sonora/rt.h"

namespace sonora::native::dehum {

class HumFinder {
public:
    enum Mains : std::uint32_t { kAuto = 0, k50 = 1, k60 = 2 };

    bool prepare(double sample_rate, std::uint32_t channels);
    // Back to searching, keeping the settings. Real-time safe.
    void reset() noexcept SONORA_RT;
    // Called with the parameters before each block; a change of mains
    // restarts the search.
    void configure(std::uint32_t mains, double adapt_s, bool hold) noexcept SONORA_RT;
    // Fast adaptation for `learn_seconds` (the Learn button).
    void learn() noexcept SONORA_RT;

    void push(const float* const* x, std::uint32_t frames) noexcept SONORA_RT;
    // One bounded job of the trackers, then the Auto decision; false when
    // there is nothing to do.
    // Cost of the next job, in units (HumTracker::next_cost); the larger of
    // the two while both are scanning.
    std::uint32_t next_cost() const noexcept;
    bool step() noexcept SONORA_RT;

    // The tracker that has locked, or null while searching.
    const dsp::HumTracker* tracker() const noexcept { return active_ >= 0 ? &trk_[active_] : nullptr; }
    // The mains frequency to report and, for the notch bank, to use: the
    // locked tracker's, or the nominal one of a chosen mains, 0 when Auto has
    // not decided.
    double f0() const noexcept;
    // 0 searching, 1 locking (a tracker is on it), 2 locked.
    int status() const noexcept;
    std::uint32_t locked_harmonics(std::uint32_t max_n) const noexcept;
    std::uint64_t generation() const noexcept { return active_ >= 0 ? trk_[active_].generation() : 0; }
    std::uint32_t channels() const noexcept { return ch_; }
    // Counts the restarts of the search: an engine holding a model of the
    // hum drops it when this changes.
    std::uint32_t epoch() const noexcept { return epoch_; }

private:
    void decide() noexcept;
    void start_search() noexcept;
    bool candidate(std::uint32_t i) const noexcept { return active_ < 0 && (mains_ == kAuto || mains_ == i + 1); }

    dsp::HumTracker trk_[2];
    std::uint32_t ch_ = 0, mains_ = k60;
    double fs_ = 48000.0, adapt_ = 2.0;
    bool hold_ = false;
    int active_ = -1;
    std::uint64_t learn_left_ = 0, lost_ = 0;
    std::uint32_t epoch_ = 0;
};

}  // namespace sonora::native::dehum
