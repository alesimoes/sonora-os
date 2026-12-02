// SPDX-License-Identifier: GPL-3.0-or-later
//
// The correlation needle (ADR-0354 section 6): the engine's reading smoothed
// with a 300 ms integration, and the last 60 seconds of the needle kept for
// the trace under it. A one-pole smoother whose time constant is the
// integration time; the caller says how much time passed, so the step
// response is exact and testable without a clock.
//
// "No reading yet" (the engine's 2) is not a correlation: the needle says it
// has none and the trace records a gap, so a silent or absent source is never
// drawn as a mono one.
#pragma once

#include <deque>

namespace sonora::ui {

class CorrelationBallistics {
public:
    static constexpr int kIntegrationMs = 300;
    static constexpr int kHistoryMs = 60000;
    static constexpr int kHistoryStepMs = 100;
    static constexpr int kHistorySamples = kHistoryMs / kHistoryStepMs;
    static constexpr float kNone = 2.0f;

    // True for a value the engine can mean: -1..1 (a hair of rounding slack).
    static bool isReading(float c);

    // One tick: the engine's reading now, and the time since the last tick.
    void update(float correlation, int dt_ms);
    // Forget the needle and the trace (a new source).
    void clear();

    bool valid() const { return valid_; }
    // The smoothed needle, -1..1; kNone while there is no reading.
    float value() const { return valid_ ? value_ : kNone; }
    // The trace, oldest first, one point per kHistoryStepMs; kNone is a gap.
    const std::deque<float>& history() const { return history_; }

    // Counts every point the trace has taken, and never goes back: a view
    // repaints when it changes.
    int steps() const { return steps_; }

private:
    int steps_ = 0;
    bool valid_ = false;
    float value_ = 0.0f;
    int acc_ms_ = 0;
    std::deque<float> history_;
};

}  // namespace sonora::ui
