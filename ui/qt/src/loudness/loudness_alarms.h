// SPDX-License-Identifier: GPL-3.0-or-later
//
// The monitor's three alarms (ADR-0354 section 6), visual only:
//   over target   the integrated loudness above target + tolerance
//   true peak     the true peak above the ceiling, LATCHED until reset: a
//                 peak that came and went is the one the operator must see
//   correlation   the correlation below a threshold (default 0) for N
//                 seconds (default 3): a mono fold-down would cancel
// Time comes from an injected clock (milliseconds, any origin), never from
// the wall. With the engine gone every alarm is off: a stale reading is not a
// fault of the programme. The thresholds belong to the user, not the session,
// and go through a store the application backs with its settings.
#pragma once

#include <cstdint>
#include <functional>

namespace sonora::ui {

struct AlarmThresholds {
    bool target_enabled = true;
    double target_lufs = -23.0;
    double tolerance_lu = 1.0;
    double ceiling_dbtp = -1.0;
    double correlation_min = 0.0;
    int correlation_hold_ms = 3000;
};

class AlarmSettingsStore {
public:
    virtual ~AlarmSettingsStore() = default;
    virtual AlarmThresholds load() const = 0;
    virtual void save(const AlarmThresholds& t) = 0;
};

struct AlarmInputs {
    bool alive = false;
    float integrated = -200.0f;     // LUFS, -200 none yet
    float true_peak_db = -200.0f;   // dBTP, the source's maximum, -200 none yet
    float correlation = 2.0f;       // -1..1, 2 none yet
};

struct AlarmState {
    bool over_target = false;
    bool true_peak = false;
    bool correlation = false;
    bool any() const { return over_target || true_peak || correlation; }
    bool operator==(const AlarmState& o) const {
        return over_target == o.over_target && true_peak == o.true_peak && correlation == o.correlation;
    }
};

class LoudnessAlarms {
public:
    using Clock = std::function<int64_t()>;   // milliseconds

    // After a reset the engine still publishes the old maximum for a moment;
    // a peak over the ceiling is not latched until this long after the reset.
    static constexpr int kRearmMs = 500;

    explicit LoudnessAlarms(Clock clock, AlarmSettingsStore* store = nullptr);

    const AlarmThresholds& thresholds() const { return t_; }
    // Clamps nonsense (negative tolerance or hold) and saves.
    void setThresholds(const AlarmThresholds& t);

    void update(const AlarmInputs& in);
    AlarmState state() const { return state_; }

    // Clears the true-peak latch and the correlation timer.
    void reset();

private:
    Clock clock_;
    AlarmSettingsStore* store_;
    AlarmThresholds t_;
    AlarmState state_;
    bool tp_latched_ = false;
    int64_t rearm_until_ = INT64_MIN;
    int64_t corr_low_since_ = -1;
    bool corr_timing_ = false;
};

}  // namespace sonora::ui
