// SPDX-License-Identifier: GPL-3.0-or-later
#include "loudness/correlation_ballistics.h"

#include <algorithm>
#include <cmath>

namespace sonora::ui {

bool CorrelationBallistics::isReading(float c) { return std::isfinite(c) && c >= -1.001f && c <= 1.001f; }

void CorrelationBallistics::update(float correlation, int dt_ms) {
    dt_ms = std::max(dt_ms, 0);
    if (!isReading(correlation)) {
        valid_ = false;
    } else {
        const float target = std::clamp(correlation, -1.0f, 1.0f);
        if (!valid_) {
            value_ = target;   // the first reading is the needle, not a ramp from nowhere
            valid_ = true;
        } else {
            const float k = 1.0f - std::exp(-static_cast<float>(dt_ms) / static_cast<float>(kIntegrationMs));
            value_ += (target - value_) * k;
        }
    }
    acc_ms_ += dt_ms;
    while (acc_ms_ >= kHistoryStepMs) {
        acc_ms_ -= kHistoryStepMs;
        history_.push_back(valid_ ? value_ : kNone);
        ++steps_;
        if (static_cast<int>(history_.size()) > kHistorySamples) history_.pop_front();
    }
}

void CorrelationBallistics::clear() {
    valid_ = false;
    value_ = 0.0f;
    acc_ms_ = 0;
    history_.clear();
    ++steps_;
}

}  // namespace sonora::ui
