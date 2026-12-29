// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Match engine's lock (match_engine.h, "Lock"): the filter in use and the
// measurement it was designed from, held for as long as the operator asks.
#include "sonora/tonaltrim/match_engine.h"

namespace sonora::tonaltrim {

void MatchEngine::set_lock(bool on) noexcept SONORA_RT {
    if (on == lock_) return;
    lock_ = on;
    if (on) {
        if (corrected_) hold_correction();  // else kernel_parts() does, with the first one
    } else if (holding_) {
        holding_ = false;
        ++learn_gen_;
    }
}

double MatchEngine::lock_progress() const noexcept SONORA_RT {
    if (holding_) return 1.0;
    const double heard = static_cast<double>(prior_frames_ + frames_);
    return std::min(1.0, heard / static_cast<double>(first_frames_));
}

void MatchEngine::hold_correction() noexcept SONORA_RT {
    // A design under way is of a newer measurement: dropped. If it was for a
    // setting instead, the forced design makes it again; if not, that one is
    // of the same numbers as the filter in use and gives the same filter. A
    // frame half way into the mean is let in: its bins must agree.
    if (phase_ >= Phase::GainPrefix) dirty_ = true;
    if (phase_ != Phase::AnaPost) phase_ = Phase::Idle;
    take_applied_measurement();
    hold_next_ = false;
    holding_ = true;
    ++learn_gen_;
}

void MatchEngine::keep_applied_measurement() noexcept SONORA_RT {
    applied_meas_db_ = meas_db_;  // same size: no allocation
    applied_outside_ = outside_;
    applied_frames_ = learned_frames_;
    corrected_ = true;
}

void MatchEngine::take_applied_measurement() noexcept SONORA_RT {
    meas_db_ = applied_meas_db_;  // same size: no allocation
    outside_ = applied_outside_;
    learned_frames_ = applied_frames_;
}

void MatchEngine::design_restored() noexcept {
    if (!held_ || !dirty_) return;
    const std::uint32_t keep = slice_;
    slice_ = 0xFFFFFFFFu;
    flat_pending_ = false;
    mix_ = goal_;  // no fade to wait for: kernel_begin()
    idx_ = 0;
    phase_ = Phase::GainFinish;
    while (phase_ != Phase::Idle) run_phase();
    slice_ = keep;
    mix_ = goal_;
    fade_hold_ = 0;
}

}  // namespace sonora::tonaltrim
