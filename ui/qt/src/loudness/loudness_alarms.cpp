// SPDX-License-Identifier: GPL-3.0-or-later
#include "loudness/loudness_alarms.h"

#include <algorithm>

#include "loudness/correlation_ballistics.h"
#include "loudness/loudness_history.h"

namespace sonora::ui {

LoudnessAlarms::LoudnessAlarms(Clock clock, AlarmSettingsStore* store)
    : clock_(std::move(clock)), store_(store) {
    if (store_) t_ = store_->load();
}

void LoudnessAlarms::setThresholds(const AlarmThresholds& t) {
    t_ = t;
    t_.tolerance_lu = std::max(t_.tolerance_lu, 0.0);
    t_.correlation_hold_ms = std::max(t_.correlation_hold_ms, 0);
    if (store_) store_->save(t_);
}

void LoudnessAlarms::update(const AlarmInputs& in) {
    const int64_t now = clock_ ? clock_() : 0;
    if (!in.alive) {
        // Nothing current is known; the latch stays for when the engine is back.
        corr_timing_ = false;
        state_ = AlarmState{};
        return;
    }
    const bool has_integrated = in.integrated > LoudnessHistory::kNone;
    state_.over_target =
        t_.target_enabled && has_integrated && in.integrated > t_.target_lufs + t_.tolerance_lu;

    const bool has_peak = in.true_peak_db > LoudnessHistory::kNone;
    if (has_peak && in.true_peak_db > t_.ceiling_dbtp && now >= rearm_until_) tp_latched_ = true;
    state_.true_peak = tp_latched_;

    if (CorrelationBallistics::isReading(in.correlation) && in.correlation < t_.correlation_min) {
        if (!corr_timing_) {
            corr_timing_ = true;
            corr_low_since_ = now;
        }
        state_.correlation = now - corr_low_since_ >= t_.correlation_hold_ms;
    } else {
        // Back in range, or no reading: the count starts again.
        corr_timing_ = false;
        state_.correlation = false;
    }
}

void LoudnessAlarms::reset() {
    tp_latched_ = false;
    corr_timing_ = false;
    state_.true_peak = false;
    state_.correlation = false;
    rearm_until_ = (clock_ ? clock_() : 0) + kRearmMs;
}

}  // namespace sonora::ui
