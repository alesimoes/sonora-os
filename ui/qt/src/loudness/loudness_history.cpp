// SPDX-License-Identifier: GPL-3.0-or-later
#include "loudness/loudness_history.h"

namespace sonora::ui {

void LoudnessHistory::push(const HistorySample& s) {
    samples_.push_back(s);
    while (static_cast<int>(samples_.size()) > kCapacity) samples_.pop_front();
    ++tick_;
}

void LoudnessHistory::clear() {
    samples_.clear();
    ++tick_;
}

}  // namespace sonora::ui
