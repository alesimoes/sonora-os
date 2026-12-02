// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the loudness monitor remembers: one sample every half second of the
// monitored source's momentary and short-term loudness, loudness range and
// integrated loudness, for thirty minutes. The histogram and the dynamics
// graph are views of it (loudness_histogram.h, dynamics_history.h); neither
// keeps a second copy. -200 is "none yet" in every field (the engine's
// convention), never a quiet reading.
#pragma once

#include <cstddef>
#include <deque>

namespace sonora::ui {

struct HistorySample {
    float momentary = -200.0f;
    float short_term = -200.0f;
    float range_lu = 0.0f;
    float integrated = -200.0f;
};

class LoudnessHistory {
public:
    static constexpr int kPeriodMs = 500;
    static constexpr int kCapacity = 3600;   // 30 minutes
    // At or under this a level is "none yet".
    static constexpr float kNone = -199.0f;

    void push(const HistorySample& s);
    void clear();
    std::size_t size() const { return samples_.size(); }
    // 0 is the oldest.
    const HistorySample& at(std::size_t i) const { return samples_[i]; }
    // Bumped by every push and clear, so a view knows when to recompute.
    int tick() const { return tick_; }

private:
    std::deque<HistorySample> samples_;
    int tick_ = 0;
};

}  // namespace sonora::ui
